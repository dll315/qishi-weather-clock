#include "clock_xiaozhi_audio.inc"
#include "clock_xiaozhi_net.inc"
#include "src/personal/grok_eyes.h"

void setXiaoEmotion(const char *name);

enum class XiaoPhase : uint8_t { Idle, Connecting, Binding, Recording, Thinking, Speaking, Error };
XiaoPhase xiaoPhase = XiaoPhase::Idle;
uint32_t xiaoPhaseSince = 0;
uint32_t xiaoDrainAt = 0;
bool xiaoReplyFinished = false;
bool xiaoTranscriptReceived = false;
lv_obj_t *xiaoPage = nullptr;
lv_obj_t *xiaoStatusLabel = nullptr;
lv_obj_t *xiaoUserLabel = nullptr;
lv_obj_t *xiaoReplyLabel = nullptr;
lv_obj_t *xiaoTalkLabel = nullptr;

void setXiaoPhase(XiaoPhase phase, const char *status = nullptr) {
  xiaoPhase = phase;
  xiaoPhaseSince = millis();
  if (!xiaoStatusLabel) return;
  const char *action = "开始对话";
  if (!status) {
    switch (phase) {
      case XiaoPhase::Idle: status = "准备就绪"; break;
      case XiaoPhase::Connecting: status = "正在连接小智"; break;
      case XiaoPhase::Binding: status = "等待设备绑定"; break;
      case XiaoPhase::Recording: status = "正在听你说"; break;
      case XiaoPhase::Thinking: status = "正在思考"; break;
      case XiaoPhase::Speaking: status = "小智正在回答"; break;
      case XiaoPhase::Error: status = "对话中断，请重试"; break;
    }
  }
  if (phase == XiaoPhase::Recording) action = "发送";
  else if (phase == XiaoPhase::Thinking || phase == XiaoPhase::Speaking ||
           phase == XiaoPhase::Connecting || phase == XiaoPhase::Binding) action = "停止";
  else if (phase == XiaoPhase::Error) action = "重试";
  lv_label_set_text(xiaoStatusLabel, status);
  lv_label_set_text(xiaoTalkLabel, action);
}

bool xiaozhiAudioOwned() {
  return xiaoPhase == XiaoPhase::Connecting || xiaoPhase == XiaoPhase::Binding ||
         xiaoPhase == XiaoPhase::Recording || xiaoPhase == XiaoPhase::Thinking ||
         xiaoPhase == XiaoPhase::Speaking;
}

void stopXiaozhiSession() {
  xiaoCancel = true;
  releaseXiaozhiMic();
  releaseXiaozhiSpeaker();
  xiaoReplyFinished = false;
  xiaoDrainAt = 0;
  setXiaoPhase(XiaoPhase::Idle);
}

void failXiaozhiSession(const char *message) {
  stopXiaozhiSession();
  setXiaoPhase(XiaoPhase::Error, message);
  if (message) setPersonalText(xiaoReplyLabel, message);
}

bool queueXiaozhiCapture(bool finalFrame = false) {
  XiaoPacket packet;
  packet.bytes = encodeXiaozhiMic(packet.data + 16, xiaozhi_wire::opusLimit, finalFrame);
  if (xiaoMicError) {
    failXiaozhiSession(xiaoMicError);
    return false;
  }
  if (packet.bytes && xQueueSend(xiaoUp, &packet, 0) != pdTRUE) {
    failXiaozhiSession("录音上传堵塞，请检查网络");
    return false;
  }
  return true;
}

void finishXiaozhiCapture() {
  if (!queueXiaozhiCapture(true)) return;
  if (!xiaoMicFrames) {
    failXiaozhiSession("没有录到声音，请说完后再发送");
    return;
  }
  Serial.printf("[Xiaozhi] Captured %u Opus frames, peak centered PCM level %u\n",
                static_cast<unsigned>(xiaoMicFrames), static_cast<unsigned>(xiaoMicSignal));
  xiaoStopCapture = true;
  releaseXiaozhiMic();
  setXiaoPhase(XiaoPhase::Thinking, "正在发送录音");
  setPersonalText(xiaoReplyLabel, "正在发送录音…");
}

void xiaozhiTalkKey() {
  if (!xiaozhiPageVisible || alarmAlertVisible || lowPowerMode) return;
  markUserActivity();
  if (xiaoPhase == XiaoPhase::Recording) {
    finishXiaozhiCapture();
    return;
  }
  if (xiaoPhase != XiaoPhase::Error && xiaoPhase != XiaoPhase::Idle) {
    stopXiaozhiSession();
    return;
  }
  if (xiaoWorkerActive) {
    setXiaoPhase(XiaoPhase::Error, "连接正在关闭，请稍后再试");
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    failXiaozhiSession("请先在设置里连接 Wi-Fi");
    return;
  }
  stopWoodenFishAudio();
  stopMusicPlayback();
  if (musicOutput) musicOutput->stop();
  if (!xiaoDown) xiaoDown = xQueueCreateWithCaps(40, sizeof(XiaoMessage),
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!xiaoUp) xiaoUp = xQueueCreateWithCaps(16, sizeof(XiaoPacket),
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  XiaozhiConfig *settings = new (std::nothrow) XiaozhiConfig(xiaozhiConfig);
  if (!xiaoDown || !xiaoUp || !settings) {
    delete settings;
    failXiaozhiSession("语音内存不足");
    return;
  }
  xQueueReset(xiaoDown);
  xQueueReset(xiaoUp);
  xiaoCancel = xiaoStopCapture = xiaoQueueFailed = false;
  xiaoTranscriptReceived = false;
  xiaoWorkerActive = true;
  if (xTaskCreate(xiaozhiWorker, "clock_xiaozhi", 10240, settings, 2, nullptr) != pdPASS) {
    xiaoWorkerActive = false;
    delete settings;
    failXiaozhiSession("语音任务启动失败");
    return;
  }
  lv_label_set_text(xiaoUserLabel, "");
  setPersonalText(xiaoReplyLabel, "连接成功后请说话。");
  lv_obj_scroll_to_y(lv_obj_get_parent(xiaoReplyLabel), 0, LV_ANIM_OFF);
  setXiaoPhase(XiaoPhase::Connecting);
}

void serviceXiaozhi() {
  if (!xiaozhiPageVisible || xiaoCancel || !xiaoDown ||
      (xiaoPhase == XiaoPhase::Idle || xiaoPhase == XiaoPhase::Error)) return;
  if (xiaoQueueFailed) {
    failXiaozhiSession("语音缓冲已满，请重试");
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    failXiaozhiSession("Wi-Fi 已断开，重连后再试");
    return;
  }
  markUserActivity();
  if (xiaoPhase == XiaoPhase::Recording) {
    if (!queueXiaozhiCapture()) return;
    if (millis() - xiaoLastMicFrameAt >= XIAO_NO_PCM_TIMEOUT_MS ||
        (!xiaoMicHasWaveform && xiaoMicFrames >= XIAO_NO_PCM_TIMEOUT_MS / XIAO_FRAME_MS)) {
      Serial.printf("[Xiaozhi] No varying microphone PCM after %u frames\n",
                    static_cast<unsigned>(xiaoMicFrames));
      failXiaozhiSession("麦克风没有信号，请重试");
      return;
    }
    if (xiaoQuietFrames >= 30 || millis() - xiaoPhaseSince >= XIAO_CAPTURE_LIMIT_MS)
      finishXiaozhiCapture();
  }
  feedXiaozhiSpeaker();
  if (xiaoPcmOffset < xiaoPcmFrames) {
    if (millis() - xiaoSpeakerProgressAt >= XIAO_SPEAKER_STALL_MS)
      failXiaozhiSession("语音播放超时，请重试");
    return;
  }
  XiaoMessage message;
  if (xQueueReceive(xiaoDown, &message, 0) == pdTRUE) {
    const char *text = reinterpret_cast<const char *>(message.data);
    switch (message.event) {
      case XiaoEvent::Status:
        setXiaoPhase(XiaoPhase::Connecting, text);
        break;
      case XiaoEvent::Bind:
        setXiaoPhase(XiaoPhase::Binding);
        if (text[0]) lv_label_set_text_fmt(xiaoUserLabel, "激活码  %s", text);
        setPersonalText(xiaoReplyLabel, text[0] ? "打开 xiaozhi.me，在小智控制台添加设备。" :
                                                 "正在确认设备绑定状态。");
        break;
      case XiaoEvent::Ready:
        if (!openXiaozhiMic()) {
          failXiaozhiSession(xiaoMicError ? xiaoMicError : "无法打开麦克风");
          return;
        }
        lv_label_set_text(xiaoUserLabel, "");
        setPersonalText(xiaoReplyLabel, "说完后停顿片刻，也可按 PWR 或点发送。");
        lv_obj_scroll_to_y(lv_obj_get_parent(xiaoReplyLabel), 0, LV_ANIM_OFF);
        setXiaoPhase(XiaoPhase::Recording);
        break;
      case XiaoEvent::CaptureSent:
        if (xiaoPhase == XiaoPhase::Thinking && !xiaoTranscriptReceived)
          setXiaoPhase(XiaoPhase::Thinking, "录音已发送，正在识别");
        break;
      case XiaoEvent::UserText:
        xiaoTranscriptReceived = true;
        setPersonalText(xiaoUserLabel, text);
        if (xiaoPhase == XiaoPhase::Thinking) setXiaoPhase(XiaoPhase::Thinking);
        break;
      case XiaoEvent::AssistantText:
        setPersonalText(xiaoReplyLabel, text);
        lv_obj_scroll_to_y(lv_obj_get_parent(xiaoReplyLabel), 0, LV_ANIM_OFF);
        break;
      case XiaoEvent::Emotion:
        setXiaoEmotion(text);
        break;
      case XiaoEvent::Speaking:
        releaseXiaozhiMic();
        xiaoReplyFinished = false;
        xiaoDrainAt = 0;
        setXiaoPhase(XiaoPhase::Speaking);
        break;
      case XiaoEvent::Finished:
        if (xiaoPhase == XiaoPhase::Recording) {
          releaseXiaozhiMic();
          setXiaoPhase(XiaoPhase::Thinking);
        }
        xiaoReplyFinished = true;
        break;
      case XiaoEvent::Opus:
        xiaoDrainAt = 0;
        if (!openXiaozhiSpeaker(message.rate, message.frameMs)) {
          failXiaozhiSession("语音回复播放设备启动失败");
          return;
        }
        if (!decodeXiaozhiSpeech(message.data, message.bytes)) {
          failXiaozhiSession("语音回复解码失败");
          return;
        }
        if (xiaoPhase != XiaoPhase::Speaking) setXiaoPhase(XiaoPhase::Speaking);
        else xiaoPhaseSince = millis();
        break;
      case XiaoEvent::Failed:
        if (!xiaoReplyFinished) failXiaozhiSession(text[0] ? text : nullptr);
        break;
    }
    return;
  }
  if (xiaoReplyFinished) {
    if (!xiaoDrainAt) {
      xiaoDrainAt = millis() + (xiaoSpeaker && xiaoSpeakerRate ?
        musicOutput->dmaCapacityFrames() * 1000UL / xiaoSpeakerRate : 0) + 300;
    } else if (static_cast<int32_t>(millis() - xiaoDrainAt) >= 0) {
      stopXiaozhiSession();
    }
  } else if ((xiaoPhase == XiaoPhase::Thinking || xiaoPhase == XiaoPhase::Speaking) &&
             millis() - xiaoPhaseSince >= 45000) {
    failXiaozhiSession(xiaoPhase == XiaoPhase::Thinking && !xiaoTranscriptReceived ?
      "录音识别超时，请重试" : "等待小智回复超时");
  } else if (!xiaoWorkerActive && uxQueueMessagesWaiting(xiaoDown) == 0) {
    failXiaozhiSession("小智连接已结束");
  }
}

struct XiaoFaceBounds {
  int x;
  int y;
};

XiaoFaceBounds xiaoFaceCenters[GROK_N_EXPR];
lv_obj_t *xiaoFace = nullptr;
lv_timer_t *xiaoFaceTimer = nullptr;
uint8_t xiaoExpressionFrom = 10;
uint8_t xiaoExpressionTo = 10;
uint32_t xiaoExpressionSince = 0;
int xiaoCloudExpression = -1;
XiaoPhase xiaoFacePhase = XiaoPhase::Idle;

struct XiaoAcceleration {
  float x, y, z;

  XiaoAcceleration operator-(const XiaoAcceleration &other) const {
    return {x - other.x, y - other.y, z - other.z};
  }

  float dot(const XiaoAcceleration &other) const {
    return x * other.x + y * other.y + z * other.z;
  }
};

struct XiaoShake {
  XiaoAcceleration previous = {}, pulse = {};
  uint32_t sampleAt = 0, pulseAt = 0;
  uint8_t pulses = 0;
  bool sampled = false;

  bool update(XiaoAcceleration sample, uint32_t now) {
    const bool recent = sampled && now - sampleAt <= 160;
    sampleAt = now;
    sampled = true;
    if (!recent) {
      previous = sample;
      pulses = 0;
      return false;
    }
    const auto change = sample - previous;
    if (change.dot(change) < 0.32f * 0.32f) return false;
    previous = sample;

    // Three alternating impulses distinguish a shake from a single bump.
    const uint32_t elapsed = now - pulseAt;
    if (!pulses || elapsed > 520) {
      pulses = 1;
    } else if (elapsed >= 55 && change.dot(pulse) < -0.075f) {
      ++pulses;
    } else {
      return false;
    }
    pulse = change;
    pulseAt = now;
    return pulses == 3;
  }
};

XiaoShake xiaoShake;
uint32_t xiaoShakeAt = 0;
bool xiaoShakeDetected = false;
constexpr uint32_t XIAO_DIZZY_MS = 1900;
constexpr uint32_t XIAO_SHAKE_COOLDOWN_MS = 2400;

bool xiaoWantsAcceleration() {
  return xiaozhiPageVisible && !lowPowerMode && !desktopStandbyVisible &&
    !appSwitcherVisible && !controlPanelVisible;
}

void sampleXiaoShake(float x, float y, float z, uint32_t now) {
  if (xiaoShakeDetected) {
    if (now - xiaoShakeAt < XIAO_SHAKE_COOLDOWN_MS) return;
    xiaoShakeDetected = false;
    xiaoShake = {};
  }
  if (xiaoShake.update({x, y, z}, now)) {
    xiaoShakeAt = now;
    xiaoShakeDetected = true;
  }
}

void setXiaoEmotion(const char *name) {
  static constexpr struct {
    const char *name;
    uint8_t expression;
  } expressions[] = {
    {"neutral", 10}, {"happy", 2}, {"laughing", 17}, {"funny", 5},
    {"sad", 16}, {"angry", 4}, {"crying", 7}, {"loving", 11},
    {"embarrassed", 23}, {"surprised", 20}, {"shocked", 1}, {"thinking", 22},
    {"winking", 8}, {"cool", 14}, {"relaxed", 19}, {"delicious", 2},
    {"kissy", 11}, {"confident", 13}, {"sleepy", 22}, {"silly", 5},
    {"confused", 8},
  };
  for (const auto &entry : expressions) {
    if (!strcmp(entry.name, name)) {
      xiaoCloudExpression = entry.expression;
      return;
    }
  }
  xiaoCloudExpression = -1;
}

uint8_t xiaoExpression(uint32_t now) {
  switch (xiaoPhase) {
    case XiaoPhase::Connecting: return 13;
    case XiaoPhase::Binding: return 1;
    case XiaoPhase::Recording: return 0;
    case XiaoPhase::Thinking:
      return xiaoCloudExpression >= 0 ? xiaoCloudExpression : 22;
    case XiaoPhase::Speaking:
      return xiaoCloudExpression >= 0 ? xiaoCloudExpression : 17;
    case XiaoPhase::Error: return 7;
    case XiaoPhase::Idle: return (now / 6600U) % 2 ? 19 : 10;
  }
  return 10;
}

void prepareXiaoFace() {
  for (uint8_t expression = 0; expression < GROK_N_EXPR; ++expression) {
    int left = 4096, right = 0, top = 4096, bottom = 0;
    for (const auto &eye : GROK_EYES[expression]) {
      for (uint8_t i = 0; i < GROK_N_PTS; ++i) {
        left = std::min<int>(left, eye[i * 2]);
        right = std::max<int>(right, eye[i * 2]);
        top = std::min<int>(top, eye[i * 2 + 1]);
        bottom = std::max<int>(bottom, eye[i * 2 + 1]);
      }
    }
    xiaoFaceCenters[expression] = {(left + right) / 2, (top + bottom) / 2};
  }
}

void drawXiaoEye(lv_draw_ctx_t *ctx, uint8_t eye, int cx, int cy,
                 float weight, float openness, lv_color_t color) {
  lv_point_t points[GROK_N_PTS];
  const auto from = xiaoFaceCenters[xiaoExpressionFrom];
  const auto to = xiaoFaceCenters[xiaoExpressionTo];
  const int16_t *a = GROK_EYES[xiaoExpressionFrom][eye];
  const int16_t *b = GROK_EYES[xiaoExpressionTo][eye];
  int top = 4096, bottom = -4096;
  for (uint8_t i = 0; i < GROK_N_PTS; ++i) {
    const int ax = a[i * 2] - from.x, ay = a[i * 2 + 1] - from.y;
    const int bx = b[i * 2] - to.x, by = b[i * 2 + 1] - to.y;
    const int x = cx + lroundf((ax + (bx - ax) * weight) / 7.1f);
    const int y = cy + lroundf((ay + (by - ay) * weight) * openness / 7.1f);
    points[i] = {static_cast<lv_coord_t>(x), static_cast<lv_coord_t>(y)};
    top = std::min(top, y);
    bottom = std::max(bottom, y);
  }
  lv_draw_rect_dsc_t fill;
  lv_draw_rect_dsc_init(&fill);
  fill.bg_color = color;
  fill.bg_opa = LV_OPA_COVER;
  const int start = std::max<int>(top, ctx->clip_area->y1);
  const int end = std::min<int>(bottom, ctx->clip_area->y2);
  for (int y = start; y <= end; ++y) {
    int crosses[GROK_N_PTS];
    uint8_t count = 0;
    for (uint8_t i = 0, previous = GROK_N_PTS - 1; i < GROK_N_PTS; previous = i++) {
      const auto p = points[i], q = points[previous];
      if ((p.y <= y && q.y > y) || (q.y <= y && p.y > y))
        crosses[count++] = p.x + (y - p.y) * (q.x - p.x) / (q.y - p.y);
    }
    std::sort(crosses, crosses + count);
    for (uint8_t i = 1; i < count; i += 2) {
      lv_area_t span;
      lv_area_set(&span, crosses[i - 1], y, crosses[i], y);
      lv_draw_rect(ctx, &fill, &span);
    }
  }
}

void drawXiaoDizzyFace(lv_draw_ctx_t *ctx, int cx, int cy, uint32_t age) {
  lv_draw_line_dsc_t line;
  lv_draw_line_dsc_init(&line);
  line.color = lv_color_hex(0xBEEFE9);
  line.width = 2;
  line.round_start = line.round_end = true;
  const float wobble = (1.0f - age / static_cast<float>(XIAO_DIZZY_MS)) * sinf(age * 0.032f);
  for (int side : {-1, 1}) {
    const int x = cx + side * 49 + lroundf(6.0f * wobble);
    const int y = cy + side * lroundf(6.0f * wobble);
    lv_point_t last{static_cast<lv_coord_t>(x), static_cast<lv_coord_t>(y)};
    for (int step = 1; step <= 30; ++step) {
      const float angle = step * 0.42f + age * 0.013f;
      const float radius = step * 0.69f;
      const lv_point_t point{static_cast<lv_coord_t>(x + lroundf(radius * cosf(angle))),
                             static_cast<lv_coord_t>(y + lroundf(radius * sinf(angle)))};
      lv_draw_line(ctx, &line, &last, &point);
      last = point;
    }
  }
}

void drawXiaoFace(lv_event_t *event) {
  auto *ctx = lv_event_get_draw_ctx(event);
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_target(event), &area);
  const int cx = (area.x1 + area.x2) / 2;
  const int cy = (area.y1 + area.y2) / 2;
  const uint32_t now = millis();
  if (xiaoShakeDetected && now - xiaoShakeAt < XIAO_DIZZY_MS) {
    drawXiaoDizzyFace(ctx, cx, cy, now - xiaoShakeAt);
    return;
  }
  const uint32_t blink = now % 5240U;
  const float openness = blink < 168 ? 0.18f + 0.82f * std::abs(static_cast<int>(blink) - 84) / 84.0f
                                     : 1.0f;
  const float progress = std::min(1.0f, (now - xiaoExpressionSince) / 240.0f);
  const float weight = progress * progress * (3.0f - 2.0f * progress);
  const int lift = lroundf(2.0f * sinf((now % 3000U) * 0.0020944f));
  const uint32_t ink = xiaoPhase == XiaoPhase::Error ? 0xFFB5A5 :
    xiaoPhase == XiaoPhase::Recording ? 0x8DF2D8 : 0xD9F0FF;
  for (uint8_t eye = 0; eye < 2; ++eye)
    drawXiaoEye(ctx, eye, cx, cy + lift, weight, openness, lv_color_hex(ink));
}

void animateXiaoFace(lv_timer_t *) {
  if (!xiaoWantsAcceleration()) return;
  const uint32_t now = millis();
  if (xiaoShakeDetected && now - xiaoShakeAt >= XIAO_SHAKE_COOLDOWN_MS)
    xiaoShakeDetected = false;
  if (xiaoFacePhase != xiaoPhase) {
    xiaoFacePhase = xiaoPhase;
    if (xiaoPhase == XiaoPhase::Idle || xiaoPhase == XiaoPhase::Recording ||
        xiaoPhase == XiaoPhase::Connecting) xiaoCloudExpression = -1;
  }
  const uint8_t next = xiaoExpression(now);
  if (next != xiaoExpressionTo) {
    xiaoExpressionFrom = xiaoExpressionTo;
    xiaoExpressionTo = next;
    xiaoExpressionSince = now;
  }
  lv_obj_invalidate(xiaoFace);
}

void showXiaozhiPage() {
  if (!xiaoPage || lowPowerMode) return;
  if (qmiReady) {
    qmi.configAccelerometer(SensorQMI8658::ACC_RANGE_4G,
      SensorQMI8658::ACC_ODR_LOWPOWER_128Hz, SensorQMI8658::LPF_OFF);
    qmi.enableAccelerometer();
  }
  xiaoShake = {};
  xiaoShakeDetected = false;
  xiaozhiPageVisible = true;
  lv_obj_clear_flag(xiaoPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(xiaoPage);
  if (xiaoFaceTimer) lv_timer_resume(xiaoFaceTimer);
  setXiaoPhase(XiaoPhase::Idle, WiFi.status() == WL_CONNECTED ?
    "准备就绪" : "请先在设置里连接 Wi-Fi");
}

void hideXiaozhiPage(bool returnToMenu) {
  if (!xiaozhiPageVisible) return;
  stopXiaozhiSession();
  xiaozhiPageVisible = false;
  if (qmiReady) {
    qmi.configAccelerometer(SensorQMI8658::ACC_RANGE_4G,
      SensorQMI8658::ACC_ODR_LOWPOWER_21Hz, SensorQMI8658::LPF_MODE_0);
    qmi.enableAccelerometer();
  }
  xiaoShake = {};
  xiaoShakeDetected = false;
  if (xiaoFaceTimer) lv_timer_pause(xiaoFaceTimer);
  lv_obj_add_flag(xiaoPage, LV_OBJ_FLAG_HIDDEN);
  if (returnToMenu && !lowPowerMode) showAppMenu(false);
}

void createXiaozhiPage(lv_obj_t *screen) {
  xiaoPage = lv_obj_create(screen);
  lv_obj_remove_style_all(xiaoPage);
  lv_obj_set_size(xiaoPage, SCREEN_WIDTH, SCREEN_HEIGHT);
  lv_obj_set_style_bg_color(xiaoPage, lv_color_hex(0x0A1521), 0);
  lv_obj_set_style_bg_grad_color(xiaoPage, lv_color_hex(0x152A3B), 0);
  lv_obj_set_style_bg_grad_dir(xiaoPage, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_bg_opa(xiaoPage, LV_OPA_COVER, 0);
  lv_obj_clear_flag(xiaoPage, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_flag(xiaoPage, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(xiaoPage, appPageGestureEvent, LV_EVENT_GESTURE, nullptr);
  auto *title = personalLabel(xiaoPage, "小智 AI", 33, 22, 216, 0xECF2FF);
  lv_obj_set_style_text_letter_space(title, 2, 0);
  xiaoStatusLabel = personalLabel(xiaoPage, "准备就绪", 33, 58, 414, 0x92DDDF);

  prepareXiaoFace();
  xiaoFace = lv_obj_create(xiaoPage);
  lv_obj_remove_style_all(xiaoFace);
  lv_obj_set_pos(xiaoFace, 126, 115);
  lv_obj_set_size(xiaoFace, 228, 112);
  lv_obj_clear_flag(xiaoFace, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(xiaoFace, drawXiaoFace, LV_EVENT_DRAW_MAIN, nullptr);
  xiaoFaceTimer = lv_timer_create(animateXiaoFace, 50, nullptr);
  if (xiaoFaceTimer) lv_timer_pause(xiaoFaceTimer);

  lv_obj_t *panel = lv_obj_create(xiaoPage);
  lv_obj_set_pos(panel, 29, 232);
  lv_obj_set_size(panel, 422, 158);
  lv_obj_set_style_radius(panel, 24, 0);
  lv_obj_set_style_pad_ver(panel, 14, 0);
  lv_obj_set_style_pad_hor(panel, 18, 0);
  lv_obj_set_style_border_width(panel, 1, 0);
  lv_obj_set_style_border_color(panel, lv_color_hex(0x334B60), 0);
  lv_obj_set_style_bg_color(panel, lv_color_hex(0x1B3040), 0);
  lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(panel, 7, 0);
  lv_obj_set_scroll_dir(panel, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_ACTIVE);
  lv_obj_add_flag(panel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  xiaoUserLabel = personalLabel(panel, "", 0, 0, 376, 0x9CC4D3);
  xiaoReplyLabel = personalLabel(panel, "按 PWR 或点「开始对话」。", 0, 0, 376, 0xEAF4FF);
  lv_obj_set_style_text_line_space(xiaoReplyLabel, 4, 0);

  auto *back = personalButton(xiaoPage, "", 30, 409, 56, 0x293F53,
                              [](lv_event_t *) { hideXiaozhiPage(true); });
  auto *backLabel = lv_obj_get_child(back, 0);
  lv_obj_set_style_text_font(backLabel, &lv_font_montserrat_20, 0);
  lv_label_set_text(backLabel, LV_SYMBOL_LEFT);
  lv_obj_t *talk = personalButton(xiaoPage, "开始对话", 102, 409, 348, 0x276278,
                                 [](lv_event_t *) { xiaozhiTalkKey(); });
  xiaoTalkLabel = lv_obj_get_child(talk, 0);
  lv_obj_add_flag(xiaoPage, LV_OBJ_FLAG_HIDDEN);
}

void loadXiaozhiSettings() {
  if (preferences.getBytesLength("xiaozhi_ws") == sizeof(xiaozhiConfig))
    preferences.getBytes("xiaozhi_ws", &xiaozhiConfig, sizeof(xiaozhiConfig));
}

void sendXiaozhiSettings() {
  String json = "{\"url\":\"" + jsonEscape(xiaozhiConfig.url) + "\",\"version\":" +
    String(xiaozhiConfig.version) + ",\"hasToken\":" +
    (xiaozhiConfig.token[0] ? "true" : "false") + "}";
  server.send(200, "application/json; charset=utf-8", json);
}

void saveXiaozhiSettings() {
  String url = server.arg("url");
  String token = server.arg("token");
  const String version = server.arg("version");
  url.trim();
  token.trim();
  if ((!url.isEmpty() && !validXiaozhiUrl(url)) ||
      (!token.isEmpty() && !url.startsWith("wss://")) ||
      !cleanXiaozhiString(token, sizeof(xiaozhiConfig.token)) ||
      (version != "1" && version != "2" && version != "3")) {
    server.send(400, "text/plain; charset=utf-8", "请检查 WebSocket 地址、令牌和协议版本");
    return;
  }
  XiaozhiConfig settings;
  if (token.isEmpty() && url.startsWith("wss://") && url == xiaozhiConfig.url &&
      !server.hasArg("clearToken")) token = xiaozhiConfig.token;
  url.toCharArray(settings.url, sizeof(settings.url));
  token.toCharArray(settings.token, sizeof(settings.token));
  settings.version = version.toInt();
  if (preferences.putBytes("xiaozhi_ws", &settings, sizeof(settings)) != sizeof(settings)) {
    server.send(500, "text/plain; charset=utf-8", "小智设置保存失败");
    return;
  }
  xiaozhiConfig = settings;
  if (xiaozhiPageVisible && xiaoWorkerActive) stopXiaozhiSession();
  sendXiaozhiSettings();
}
