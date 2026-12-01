// ES7210 register setup follows Espressif esp_codec_dev's slave-mode path.
// XiaoZhi's BoxAudioCodec uses MIC1 (TDM slot 0) for speech on this board.
constexpr uint8_t XIAO_ADC_ADDRESS = 0x40;
constexpr int XIAO_CAPTURE_RATE = 16000;
constexpr int XIAO_ADC_RATE = 24000;
constexpr int XIAO_FRAME_MS = 60;
constexpr size_t XIAO_FRAME_SAMPLES = XIAO_CAPTURE_RATE * XIAO_FRAME_MS / 1000;
constexpr size_t XIAO_CAPTURE_SLOTS = 4;
constexpr size_t XIAO_ADC_FRAME_SAMPLES = XIAO_ADC_RATE * XIAO_FRAME_MS / 1000;
static_assert(XIAO_ADC_FRAME_SAMPLES * 2 == XIAO_FRAME_SAMPLES * 3);
constexpr uint32_t XIAO_CAPTURE_LIMIT_MS = 30000;
constexpr uint32_t XIAO_NO_PCM_TIMEOUT_MS = 1500;

i2s_chan_handle_t xiaoMic = nullptr;
void *xiaoEncoder = nullptr;
void *xiaoDecoder = nullptr;
bool xiaoSpeaker = false;
int xiaoSpeakerRate = 0;
int xiaoSpeakerFrameMs = 0;
size_t xiaoCapturedBytes = 0;
uint32_t xiaoOpusBufferBytes = 0;
const char *xiaoMicError = nullptr;
bool xiaoMicEnabled = false;
bool xiaoAdcTouched = false;
uint32_t xiaoLastMicFrameAt = 0;
uint16_t xiaoMicFrames = 0;
uint32_t xiaoMicSignal = 0;
bool xiaoMicHasWaveform = false;
int32_t xiaoMicDcQ8 = 0;
uint16_t xiaoGainQ8 = 256;
uint8_t xiaoSpeechFrames = 0;
uint8_t xiaoQuietFrames = 0;
bool xiaoSpeechDetected = false;
alignas(4) int16_t xiaoTdm[XIAO_ADC_FRAME_SAMPLES * XIAO_CAPTURE_SLOTS];
alignas(4) int16_t xiaoMono[XIAO_FRAME_SAMPLES];
alignas(4) uint8_t xiaoEncodedFrame[xiaozhi_wire::opusLimit];
alignas(4) int16_t xiaoPcm[48000 * 120 / 1000];
size_t xiaoPcmFrames = 0;
size_t xiaoPcmOffset = 0;
constexpr uint32_t XIAO_SPEAKER_STALL_MS = 1500;
uint32_t xiaoSpeakerProgressAt = 0;

bool xiaoAdcWrite(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(XIAO_ADC_ADDRESS);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

void releaseXiaozhiMic() {
  if (xiaoAdcTouched) {
    xiaoAdcWrite(0x01, 0x7f);
    xiaoAdcWrite(0x06, 0x07);
    xiaoAdcWrite(0x4b, 0xff);
    xiaoAdcWrite(0x40, 0xc0);
    xiaoAdcTouched = false;
  }
  if (xiaoMic) {
    if (xiaoMicEnabled) i2s_channel_disable(xiaoMic);
    i2s_del_channel(xiaoMic);
    xiaoMic = nullptr;
    xiaoMicEnabled = false;
  }
  if (xiaoEncoder) {
    esp_opus_enc_close(xiaoEncoder);
    xiaoEncoder = nullptr;
  }
  xiaoCapturedBytes = 0;
  xiaoOpusBufferBytes = 0;
}

bool xiaozhiMicFailure(const char *message, const char *stage, int code) {
  xiaoMicError = message;
  Serial.printf("[Xiaozhi] %s: %d\n", stage, code);
  releaseXiaozhiMic();
  return false;
}

bool openXiaozhiMic() {
  xiaoMicError = nullptr;
  xiaoMicFrames = 0;
  xiaoMicDcQ8 = 0;
  xiaoGainQ8 = 256;
  xiaoMicSignal = 0;
  xiaoMicHasWaveform = false;
  xiaoSpeechFrames = xiaoQuietFrames = 0;
  xiaoSpeechDetected = false;
  // ALDO1 feeds the microphone. Keep the rail enabled when capture ends.
  if (pmuReady && !power.isEnableALDO1()) {
    if (!power.setALDO1Voltage(3300) || !power.enableALDO1())
      return xiaozhiMicFailure("麦克风供电启动失败", "ALDO1 startup", ESP_FAIL);
    delay(10);
  }
  Wire.beginTransmission(XIAO_ADC_ADDRESS);
  const int ack = Wire.endTransmission();
  if (ack) return xiaozhiMicFailure("找不到麦克风芯片 ES7210", "ES7210 I2C probe", ack);

  esp_opus_enc_config_t opus = ESP_OPUS_ENC_CONFIG_DEFAULT();
  opus.sample_rate = XIAO_CAPTURE_RATE;
  opus.channel = ESP_AUDIO_MONO;
  opus.bits_per_sample = ESP_AUDIO_BIT16;
  opus.bitrate = 24000;
  opus.frame_duration = ESP_OPUS_ENC_FRAME_DURATION_60_MS;
  opus.complexity = 2;
  opus.enable_dtx = false;
  const auto encoderResult = esp_opus_enc_open(&opus, sizeof(opus), &xiaoEncoder);
  if (encoderResult != ESP_AUDIO_ERR_OK)
    return xiaozhiMicFailure("语音编码器启动失败", "Opus encoder startup", encoderResult);
  int inputBytes = 0;
  int outputBytes = 0;
  const auto frameResult = esp_opus_enc_get_frame_size(xiaoEncoder, &inputBytes, &outputBytes);
  if (frameResult != ESP_AUDIO_ERR_OK || inputBytes != sizeof(xiaoMono) ||
      outputBytes <= 0 || static_cast<size_t>(outputBytes) > sizeof(xiaoEncodedFrame)) {
    Serial.printf("[Xiaozhi] Opus frame needs %d PCM and %d output bytes\n", inputBytes, outputBytes);
    return xiaozhiMicFailure("语音编码器缓冲区配置失败", "Opus frame size", frameResult);
  }
  xiaoOpusBufferBytes = outputBytes;
  i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  channel.dma_desc_num = 12;
  channel.dma_frame_num = 240;
  auto i2sResult = i2s_new_channel(&channel, nullptr, &xiaoMic);
  if (i2sResult != ESP_OK) return xiaozhiMicFailure("麦克风 I2S 通道打开失败", "I2S RX allocation", i2sResult);
  i2s_tdm_config_t tdm = {};
  tdm.clk_cfg = I2S_TDM_CLK_DEFAULT_CONFIG(XIAO_ADC_RATE);
  tdm.slot_cfg = I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(
    I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO,
    static_cast<i2s_tdm_slot_mask_t>(I2S_TDM_SLOT0 | I2S_TDM_SLOT1 |
                                    I2S_TDM_SLOT2 | I2S_TDM_SLOT3));
  tdm.slot_cfg.total_slot = XIAO_CAPTURE_SLOTS;
  tdm.slot_cfg.left_align = false;
  tdm.gpio_cfg.mclk = static_cast<gpio_num_t>(I2S_MCLK_PIN);
  tdm.gpio_cfg.bclk = static_cast<gpio_num_t>(I2S_BCLK_PIN);
  tdm.gpio_cfg.ws = static_cast<gpio_num_t>(I2S_WS_PIN);
  tdm.gpio_cfg.dout = GPIO_NUM_NC;
  tdm.gpio_cfg.din = static_cast<gpio_num_t>(PIN_ES7210_DIN);
  i2sResult = i2s_channel_init_tdm_mode(xiaoMic, &tdm);
  if (i2sResult != ESP_OK) return xiaozhiMicFailure("麦克风 I2S 配置失败", "I2S TDM configuration", i2sResult);
  i2sResult = i2s_channel_enable(xiaoMic);
  if (i2sResult != ESP_OK) return xiaozhiMicFailure("麦克风 I2S 启动失败", "I2S RX enable", i2sResult);
  xiaoMicEnabled = true;
  constexpr uint8_t setup[][2] = {
    {0x00, 0xff}, {0x00, 0x41}, {0x01, 0x3f}, {0x09, 0x30}, {0x0a, 0x30},
    {0x23, 0x2a}, {0x22, 0x0a}, {0x20, 0x0a}, {0x21, 0x2a}, {0x08, 0x00},
    {0x40, 0x43}, {0x41, 0x70}, {0x42, 0x70}, {0x07, 0x20}, {0x02, 0xc1},
    {0x4b, 0x00}, {0x4c, 0xff}, {0x43, 0x1a}, {0x44, 0x1a}, {0x45, 0x00},
    {0x46, 0x00}, {0x11, 0x60}, {0x12, 0x02}, {0x01, 0x34}, {0x06, 0x00},
    {0x47, 0x08}, {0x48, 0x08}, {0x49, 0xff}, {0x4a, 0xff},
    {0x00, 0x71}, {0x00, 0x41}, {0x15, 0x00},
  };
  xiaoAdcTouched = true;
  for (const auto &item : setup) {
    if (!xiaoAdcWrite(item[0], item[1]))
      return xiaozhiMicFailure("麦克风芯片初始化失败", "ES7210 register write", item[0]);
  }
  xiaoLastMicFrameAt = millis();
  Serial.printf("[Xiaozhi] MIC1 ready, DIN %d, %d Hz, %d ms, PCM %d B, Opus buffer %d B\n",
                PIN_ES7210_DIN, XIAO_CAPTURE_RATE, XIAO_FRAME_MS, inputBytes, outputBytes);
  return true;
}

// Called only by the Arduino loop, never by a networking callback.
size_t encodeXiaozhiMic(uint8_t *packet, size_t capacity, bool finish = false) {
  if (!xiaoMic || !xiaoEncoder) return 0;
  auto *bytes = reinterpret_cast<uint8_t *>(xiaoTdm);
  size_t read = 0;
  const auto result = i2s_channel_read(xiaoMic, bytes + xiaoCapturedBytes,
                                      sizeof(xiaoTdm) - xiaoCapturedBytes, &read, 0);
  if (result != ESP_OK && result != ESP_ERR_TIMEOUT) {
    xiaozhiMicFailure("麦克风读取失败", "I2S RX read", result);
    return 0;
  }
  xiaoCapturedBytes += read;
  const size_t sourceSamples = xiaoCapturedBytes / (XIAO_CAPTURE_SLOTS * sizeof(int16_t));
  if (sourceSamples < XIAO_ADC_FRAME_SAMPLES && (!finish || sourceSamples < 3)) return 0;
  xiaoCapturedBytes = 0;
  uint32_t deviation = 0;
  uint32_t peak = 0;
  size_t samples = 0;
  auto append = [&](int32_t value) {
    const int32_t sampleQ8 = value * 256;
    if (!xiaoMicFrames && !samples) xiaoMicDcQ8 = sampleQ8;
    xiaoMicDcQ8 += (sampleQ8 - xiaoMicDcQ8) / 64;
    const int32_t centered = std::clamp<int32_t>((sampleQ8 - xiaoMicDcQ8) / 256, -32768, 32767);
    xiaoMono[samples++] = centered;
    const uint32_t magnitude = std::abs(centered);
    deviation += magnitude;
    peak = max(peak, magnitude);
  };
  // Convert the board's 24 kHz MIC1 input to the 16 kHz Opus wire rate.
  for (size_t i = 0; i + 2 < sourceSamples; i += 3) {
    const int32_t first = xiaoTdm[i * XIAO_CAPTURE_SLOTS];
    const int32_t mid = xiaoTdm[(i + 1) * XIAO_CAPTURE_SLOTS];
    const int32_t last = xiaoTdm[(i + 2) * XIAO_CAPTURE_SLOTS];
    append((2 * first + mid) / 3);
    append((mid + 2 * last) / 3);
  }
  const uint32_t level = deviation / samples;
  const uint16_t desiredGain = level < 70 ? 256 :
    std::clamp<uint32_t>(24000U * 256 / max<uint32_t>(peak, 1), 112, 768);
  xiaoGainQ8 = desiredGain < xiaoGainQ8 ? desiredGain : (3 * xiaoGainQ8 + desiredGain) / 4;
  for (size_t i = 0; i < samples; ++i)
    xiaoMono[i] = std::clamp<int32_t>(static_cast<int32_t>(xiaoMono[i]) * xiaoGainQ8 / 256, -32768, 32767);
  std::fill(xiaoMono + samples, xiaoMono + XIAO_FRAME_SAMPLES, 0);
  xiaoMicHasWaveform |= peak >= 8;
  if (level > xiaoMicSignal) xiaoMicSignal = level;
  xiaoLastMicFrameAt = millis();
  ++xiaoMicFrames;
  // Submit after sustained speech and about 1.8 s of quiet. The manual send
  // action stays available for quiet speakers and noisy rooms.
  if (xiaoMicFrames > 2) {
    if (level >= 180 && xiaoSpeechFrames < 3) ++xiaoSpeechFrames;
    else if (level < 180 && !xiaoSpeechDetected) xiaoSpeechFrames = 0;
    if (xiaoSpeechFrames == 3) xiaoSpeechDetected = true;
    if (xiaoSpeechDetected) xiaoQuietFrames = level < 85 ? xiaoQuietFrames + 1 : 0;
  }
  esp_audio_enc_in_frame_t input = {};
  input.buffer = reinterpret_cast<uint8_t *>(xiaoMono);
  input.len = sizeof(xiaoMono);
  esp_audio_enc_out_frame_t output = {};
  output.buffer = xiaoEncodedFrame;
  output.len = xiaoOpusBufferBytes;
  const auto encoded = esp_opus_enc_process(xiaoEncoder, &input, &output);
  if (encoded != ESP_AUDIO_ERR_OK || !output.encoded_bytes ||
      output.encoded_bytes > output.len || output.encoded_bytes > capacity) {
    Serial.printf("[Xiaozhi] Opus encode PCM %lu B, output %lu/%lu B, packet capacity %u B\n",
                  static_cast<unsigned long>(input.len), static_cast<unsigned long>(output.encoded_bytes),
                  static_cast<unsigned long>(output.len), static_cast<unsigned>(capacity));
    xiaozhiMicFailure("录音编码失败", "Opus encode", encoded);
    return 0;
  }
  memcpy(packet, xiaoEncodedFrame, output.encoded_bytes);
  return output.encoded_bytes;
}

void releaseXiaozhiSpeaker() {
  if (xiaoSpeaker) {
    digitalWrite(AUDIO_PA_PIN, LOW);
    if (musicOutput) musicOutput->stop();
  }
  if (xiaoDecoder) esp_opus_dec_close(xiaoDecoder);
  xiaoDecoder = nullptr;
  xiaoSpeaker = false;
  xiaoPcmFrames = xiaoPcmOffset = 0;
}

bool openXiaozhiSpeaker(int rate, int frameMs) {
  if (xiaoSpeaker && xiaoSpeakerRate == rate && xiaoSpeakerFrameMs == frameMs) return true;
  releaseXiaozhiMic();
  releaseXiaozhiSpeaker();
  esp_opus_dec_cfg_t opus = ESP_OPUS_DEC_CONFIG_DEFAULT();
  opus.sample_rate = rate;
  opus.channel = 1;
  constexpr int durations[] = {0, 5, 10, 20, 40, 60, 80, 100, 120};
  for (uint8_t index = 1; index < sizeof(durations) / sizeof(durations[0]); ++index) {
    if (frameMs == durations[index])
      opus.frame_duration = static_cast<esp_opus_dec_frame_duration_t>(index);
  }
  const auto result = esp_opus_dec_open(&opus, sizeof(opus), &xiaoDecoder);
  if (result != ESP_AUDIO_ERR_OK) {
    Serial.printf("[Xiaozhi] Opus decoder startup: %d (%d Hz, %d ms)\n", result, rate, frameMs);
    return false;
  }
  if (!initializeMusicCodec() || !musicOutput || !musicOutput->SetRate(rate) ||
      !musicOutput->SetChannels(2) || !musicOutput->begin()) {
    releaseXiaozhiSpeaker();
    return false;
  }
  xiaoSpeaker = true;
  xiaoSpeakerRate = rate;
  xiaoSpeakerFrameMs = frameMs;
  digitalWrite(AUDIO_PA_PIN, HIGH);
  return true;
}

bool decodeXiaozhiSpeech(uint8_t *data, size_t bytes) {
  esp_audio_dec_in_raw_t input = {};
  input.buffer = data;
  input.len = bytes;
  esp_audio_dec_out_frame_t output = {};
  output.buffer = reinterpret_cast<uint8_t *>(xiaoPcm);
  output.len = sizeof(xiaoPcm);
  esp_audio_dec_info_t info = {};
  const auto result = esp_opus_dec_decode(xiaoDecoder, &input, &output, &info);
  if (result != ESP_AUDIO_ERR_OK || !output.decoded_size ||
      output.decoded_size > sizeof(xiaoPcm) || output.decoded_size % sizeof(int16_t)) {
    Serial.printf("[Xiaozhi] Opus decode: %d (%u bytes)\n", result, static_cast<unsigned>(bytes));
    return false;
  }
  xiaoPcmFrames = output.decoded_size / sizeof(int16_t);
  xiaoPcmOffset = 0;
  xiaoSpeakerProgressAt = millis();
  return true;
}

void feedXiaozhiSpeaker() {
  if (!xiaoSpeaker || !musicOutput || xiaoPcmOffset >= xiaoPcmFrames) return;
  const uint16_t written = musicOutput->consumeMonoSamples(
    xiaoPcm + xiaoPcmOffset, min<size_t>(768, xiaoPcmFrames - xiaoPcmOffset));
  xiaoPcmOffset += written;
  if (written) xiaoSpeakerProgressAt = millis();
}
