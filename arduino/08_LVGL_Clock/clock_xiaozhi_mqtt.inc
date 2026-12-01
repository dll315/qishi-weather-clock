// XiaoZhi v2.6.0 MQTT control and interoperable encrypted UDP audio.
// Protocol reference: 78/xiaozhi-esp32, main/protocols/mqtt_protocol.cc.
constexpr size_t XIAO_UDP_HEADER = 16;

struct XiaoMqttState {
  std::atomic<bool> connected{false}, subscribed{false}, closed{false};
  std::atomic<bool> helloReceived{false}, helloValid{false}, remoteGoodbye{false};
  char session[92] = {};
  char udpHost[254] = {};
  uint16_t udpPort = 0;
  uint16_t rate = 24000;
  uint8_t frameMs = 60;
  uint8_t key[16] = {};
  uint8_t nonce[XIAO_UDP_HEADER] = {};
  char json[4096] = {};
  size_t used = 0;
};

int xiaoHexDigit(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

bool xiaoMqttKey(const char *hex, uint8_t (&target)[16]) {
  if (strlen(hex) != sizeof(target) * 2) return false;
  for (size_t i = 0; i < sizeof(target); ++i) {
    const int high = xiaoHexDigit(hex[2 * i]);
    const int low = xiaoHexDigit(hex[2 * i + 1]);
    if (high < 0 || low < 0) return false;
    target[i] = (high << 4) | low;
  }
  return true;
}

bool readXiaoMqttHello(XiaoMqttState &state, cJSON *json) {
  if (strcmp(xiaozhiJsonString(json, "transport"), "udp")) return false;
  const char *session = xiaozhiJsonString(json, "session_id");
  if (!session[0] || strlcpy(state.session, session, sizeof(state.session)) >= sizeof(state.session))
    return false;
  cJSON *udp = cJSON_GetObjectItemCaseSensitive(json, "udp");
  const auto *port = cJSON_GetObjectItemCaseSensitive(udp, "port");
  const char *host = xiaozhiJsonString(udp, "server");
  if (!host[0] || strlcpy(state.udpHost, host, sizeof(state.udpHost)) >= sizeof(state.udpHost) ||
      !cJSON_IsNumber(port) || port->valueint < 1 || port->valueint > UINT16_MAX ||
      !xiaoMqttKey(xiaozhiJsonString(udp, "key"), state.key) ||
      !xiaoMqttKey(xiaozhiJsonString(udp, "nonce"), state.nonce) || state.nonce[0] != 1)
    return false;
  state.udpPort = port->valueint;

  cJSON *audio = cJSON_GetObjectItemCaseSensitive(json, "audio_params");
  const auto *rate = cJSON_GetObjectItemCaseSensitive(audio, "sample_rate");
  const auto *frame = cJSON_GetObjectItemCaseSensitive(audio, "frame_duration");
  if (cJSON_IsNumber(rate)) {
    switch (rate->valueint) {
      case 8000: case 12000: case 16000: case 24000: case 48000:
        state.rate = rate->valueint;
        break;
      default: return false;
    }
  }
  if (cJSON_IsNumber(frame)) {
    switch (frame->valueint) {
      case 5: case 10: case 20: case 40: case 60: case 80: case 100: case 120:
        state.frameMs = frame->valueint;
        break;
      default: return false;
    }
  }
  return true;
}

void xiaoMqttEvent(void *context, esp_event_base_t, int32_t event, void *data) {
  auto &state = *static_cast<XiaoMqttState *>(context);
  const auto *packet = static_cast<esp_mqtt_event_t *>(data);
  switch (event) {
    case MQTT_EVENT_CONNECTED: state.connected = true; return;
    case MQTT_EVENT_SUBSCRIBED: state.subscribed = true; return;
    case MQTT_EVENT_ERROR:
    case MQTT_EVENT_DISCONNECTED: state.closed = true; return;
    case MQTT_EVENT_DATA: break;
    default: return;
  }
  if (xiaoCancel) return;
  if (packet->current_data_offset == 0) state.used = 0;
  if (packet->current_data_offset < 0 || packet->data_len < 0 ||
      packet->total_data_len < 1 || packet->total_data_len >= sizeof(state.json) ||
      static_cast<size_t>(packet->current_data_offset) != state.used ||
      packet->data_len > packet->total_data_len - packet->current_data_offset ||
      (packet->data_len && !packet->data)) {
    state.used = 0;
    return;
  }
  if (packet->data_len) memcpy(state.json + state.used, packet->data, packet->data_len);
  state.used += packet->data_len;
  if (state.used != static_cast<size_t>(packet->total_data_len)) return;
  state.json[state.used] = 0;
  std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(cJSON_Parse(state.json), cJSON_Delete);
  if (!json) return;
  const char *type = xiaozhiJsonString(json.get(), "type");
  if (!strcmp(type, "hello") && !state.helloReceived) {
    state.helloValid = readXiaoMqttHello(state, json.get());
    state.helloReceived = true;
  } else if (state.helloValid) {
    const char *session = xiaozhiJsonString(json.get(), "session_id");
    if (session[0] && strcmp(session, state.session)) return;
    if (!strcmp(type, "goodbye")) {
      if (session[0]) state.remoteGoodbye = true;
    } else {
      receiveXiaoJson(json.get());
    }
  }
}

bool waitXiaoMqtt(const XiaoMqttState &state, const std::atomic<bool> &signal, uint32_t timeout) {
  const uint32_t start = millis();
  while (!signal && !state.closed && !xiaoCancel && millis() - start < timeout)
    vTaskDelay(pdMS_TO_TICKS(20));
  return signal && !state.closed && !xiaoCancel;
}

bool publishXiaoMqtt(esp_mqtt_client_handle_t client, const std::string &topic, const char *text) {
  return esp_mqtt_client_publish(client, topic.c_str(), text, 0, 0, 0) >= 0;
}

bool sendXiaoMqttControl(esp_mqtt_client_handle_t client, const std::string &topic,
                         const char *session, const char *type, const char *state = nullptr) {
  std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(cJSON_CreateObject(), cJSON_Delete);
  if (!json || !cJSON_AddStringToObject(json.get(), "type", type) ||
      !cJSON_AddStringToObject(json.get(), "session_id", session)) return false;
  if (state && (!cJSON_AddStringToObject(json.get(), "state", state) ||
      (!strcmp(state, "start") && !cJSON_AddStringToObject(json.get(), "mode", "manual"))))
    return false;
  std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_PrintUnformatted(json.get()), cJSON_free);
  return text && publishXiaoMqtt(client, topic, text.get());
}

int openXiaoUdp(const XiaoMqttState &state) {
  addrinfo hints = {};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_DGRAM;
  char port[6];
  snprintf(port, sizeof(port), "%u", static_cast<unsigned>(state.udpPort));
  addrinfo *addresses = nullptr;
  if (getaddrinfo(state.udpHost, port, &hints, &addresses) != 0) return -1;
  int fd = -1;
  for (const addrinfo *a = addresses; a && !xiaoCancel; a = a->ai_next) {
    fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (fd >= 0 && connect(fd, a->ai_addr, a->ai_addrlen) == 0) break;
    if (fd >= 0) lwip_close(fd);
    fd = -1;
  }
  freeaddrinfo(addresses);
  return fd;
}

bool cryptXiaoUdp(mbedtls_aes_context &aes, const uint8_t *header, size_t size,
                  const uint8_t *input, uint8_t *output) {
  uint8_t counter[XIAO_UDP_HEADER], stream[XIAO_UDP_HEADER] = {};
  memcpy(counter, header, sizeof(counter));
  size_t offset = 0;
  return mbedtls_aes_crypt_ctr(&aes, size, &offset, counter, stream, input, output) == 0;
}

const char *workXiaoUdp(esp_mqtt_client_handle_t mqtt, const std::string &topic,
                        XiaoMqttState &state, int udp, mbedtls_aes_context &aes) {
  if (!sendXiaoMqttControl(mqtt, topic, state.session, "listen", "start"))
    return "小智未能开始录音会话";
  postXiao(XiaoEvent::Ready);
  uint32_t sent = 0, received = 0;
  bool stopped = false;
  uint8_t datagram[XIAO_UDP_HEADER + xiaozhi_wire::opusLimit + 1];
  uint8_t plaintext[xiaozhi_wire::opusLimit];
  while (!xiaoCancel && !xiaoQueueFailed && !state.closed && !state.remoteGoodbye) {
    XiaoPacket packet;
    if (xQueueReceive(xiaoUp, &packet, pdMS_TO_TICKS(10)) == pdTRUE) {
      memcpy(datagram, state.nonce, XIAO_UDP_HEADER);
      xiaozhi_wire::putNumber(datagram + 2, 2, packet.bytes);
      xiaozhi_wire::putNumber(datagram + 8, 4, millis());
      xiaozhi_wire::putNumber(datagram + 12, 4, ++sent);
      const size_t size = XIAO_UDP_HEADER + packet.bytes;
      if (!packet.bytes || packet.bytes > xiaozhi_wire::opusLimit ||
          !cryptXiaoUdp(aes, datagram, packet.bytes, packet.data + 16, datagram + XIAO_UDP_HEADER) ||
          send(udp, datagram, size, MSG_DONTWAIT) != static_cast<int>(size))
        return "麦克风语音上传失败";
    } else if (xiaoStopCapture && !stopped && uxQueueMessagesWaiting(xiaoUp) == 0) {
      if (!sent || !sendXiaoMqttControl(mqtt, topic, state.session, "listen", "stop"))
        return "录音提交失败，请重试";
      stopped = true;
      postXiao(XiaoEvent::CaptureSent);
    }
    for (int i = 0; i < 4 && !xiaoCancel; ++i) {
      const int size = recv(udp, datagram, sizeof(datagram), MSG_DONTWAIT);
      if (size <= static_cast<int>(XIAO_UDP_HEADER)) break;
      const size_t audioSize = size - XIAO_UDP_HEADER;
      if (datagram[0] != 1 || audioSize > xiaozhi_wire::opusLimit ||
          xiaozhi_wire::number(datagram + 2, 2) != audioSize) continue;
      const uint32_t sequence = xiaozhi_wire::number(datagram + 12, 4);
      if (sequence <= received ||
          !cryptXiaoUdp(aes, datagram, audioSize, datagram + XIAO_UDP_HEADER, plaintext))
        continue;
      received = sequence;
      postXiaoOpus(plaintext, audioSize, state.rate, state.frameMs);
    }
  }
  if (!state.closed && !state.remoteGoodbye)
    sendXiaoMqttControl(mqtt, topic, state.session, "goodbye");
  if (state.remoteGoodbye) {
    postXiao(XiaoEvent::Finished);
    return nullptr;
  }
  return state.closed ? "小智 MQTT 连接已断开" : nullptr;
}

const char *openXiaoMqttAudio(esp_mqtt_client_handle_t mqtt, XiaoMqttState &state,
                              const XiaozhiActivationClient::Info &info) {
  if (!waitXiaoMqtt(state, state.connected, 8000)) return "小智 MQTT 连接失败";
  if (!info.mqtt_subscribe_topic.empty() &&
      (esp_mqtt_client_subscribe(mqtt, info.mqtt_subscribe_topic.c_str(), 0) < 0 ||
       !waitXiaoMqtt(state, state.subscribed, 2500))) return "小智 MQTT 订阅失败";
  postXiao(XiaoEvent::Status, "正在开启小智语音通道");
  constexpr char hello[] =
    "{\"type\":\"hello\",\"version\":3,\"transport\":\"udp\","
    "\"audio_params\":{\"format\":\"opus\",\"sample_rate\":16000,"
    "\"channels\":1,\"frame_duration\":60}}";
  if (!publishXiaoMqtt(mqtt, info.mqtt_publish_topic, hello) ||
      !waitXiaoMqtt(state, state.helloReceived, 10000)) return "小智语音握手超时";
  if (!state.helloValid) return "小智语音通道参数无效";
  const int udp = openXiaoUdp(state);
  if (udp < 0) return "无法连接小智 UDP 音频";
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  const char *error = mbedtls_aes_setkey_enc(&aes, state.key, 128) == 0 ?
    workXiaoUdp(mqtt, info.mqtt_publish_topic, state, udp, aes) : "语音加密初始化失败";
  mbedtls_aes_free(&aes);
  lwip_close(udp);
  return error;
}

void runXiaozhiMqtt(const XiaozhiActivationClient::Info &info) {
  if (xiaoCancel) return;
  std::string endpoint = info.mqtt_endpoint;
  if (endpoint.compare(0, 8, "mqtts://") == 0) endpoint.erase(0, 8);
  if (endpoint.find(':') == std::string::npos) endpoint += ":8883";
  const auto colon = endpoint.find(':');
  const auto host = endpoint.substr(0, colon);
  const auto port = endpoint.substr(colon + 1);
  if (host.empty() || host.size() > 253 || port.empty() || port.size() > 5 ||
      host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") !=
        std::string::npos || port.find_first_not_of("0123456789") != std::string::npos ||
      strtol(port.c_str(), nullptr, 10) < 1 || strtol(port.c_str(), nullptr, 10) > 65535) {
    postXiao(XiaoEvent::Failed, "小智 MQTT 服务地址无效");
    return;
  }
  std::unique_ptr<XiaoMqttState> state(new (std::nothrow) XiaoMqttState);
  if (!state) {
    postXiao(XiaoEvent::Failed, "语音内存不足");
    return;
  }
  const std::string uri = "mqtts://" + endpoint;
  esp_mqtt_client_config_t config = {};
  config.broker.address.uri = uri.c_str();
  config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
  config.credentials.client_id = info.mqtt_client_id.c_str();
  if (!info.mqtt_username.empty()) config.credentials.username = info.mqtt_username.c_str();
  if (!info.mqtt_password.empty()) config.credentials.authentication.password = info.mqtt_password.c_str();
  config.session.keepalive = std::max(30, std::min(900, info.mqtt_keepalive));
  config.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
  config.network.disable_auto_reconnect = true;
  config.network.timeout_ms = 4500;
  config.task.stack_size = 8192;
  config.buffer.size = 2048;
  esp_mqtt_client_handle_t client = esp_mqtt_client_init(&config);
  if (!client) {
    postXiao(XiaoEvent::Failed, "无法创建小智 MQTT 连接");
    return;
  }
  postXiao(XiaoEvent::Status, "正在连接小智 MQTT");
  const char *error = "启动小智 MQTT 失败";
  if (esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, xiaoMqttEvent, state.get()) == ESP_OK &&
      esp_mqtt_client_start(client) == ESP_OK)
    error = openXiaoMqttAudio(client, *state, info);
  if (error && !xiaoCancel && !xiaoQueueFailed) postXiao(XiaoEvent::Failed, error);
  esp_mqtt_client_destroy(client);
}
