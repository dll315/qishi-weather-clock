// Runs separately from LVGL and the board audio driver. WebSocket callbacks
// copy events into the queue while the session's context is still alive.
using esp_brookesia::apps::XiaozhiActivationClient;
constexpr size_t XIAO_SOCKET_LIMIT = 4096;

struct XiaozhiConfig {
  char url[289] = {};
  char token[193] = {};
  uint8_t version = 1;
};

enum class XiaoEvent : uint8_t {
  Status, Bind, Ready, CaptureSent, UserText, AssistantText, Emotion, Speaking, Finished, Opus, Failed
};

struct XiaoMessage {
  XiaoEvent event;
  uint16_t bytes = 0;
  uint16_t rate = 0;
  uint8_t frameMs = 60;
  uint8_t data[xiaozhi_wire::opusLimit] = {};
};

struct XiaoPacket {
  uint16_t bytes = 0;
  uint8_t data[xiaozhi_wire::opusLimit + 16] = {};
};

XiaozhiConfig xiaozhiConfig;
QueueHandle_t xiaoDown = nullptr;
QueueHandle_t xiaoUp = nullptr;
std::atomic<bool> xiaoWorkerActive{false};
std::atomic<bool> xiaoCancel{false};
std::atomic<bool> xiaoStopCapture{false};
std::atomic<bool> xiaoQueueFailed{false};

void postXiao(XiaoEvent event, const char *text = nullptr) {
  XiaoMessage message = {event};
  if (text) copyQuoteText(reinterpret_cast<char *>(message.data), 433, String(text));
  if (xQueueSend(xiaoDown, &message, 0) != pdTRUE) xiaoQueueFailed = true;
}

struct XiaoSocket {
  int version = 1;
  int rate = 24000;
  int frameMs = 60;
  std::atomic<bool> connected{false};
  std::atomic<bool> closed{false};
  std::atomic<bool> hello{false};
  std::atomic<bool> badHello{false};
  std::atomic<int> httpStatus{0};
  std::atomic<int> certificateFlags{0};
  char session[92] = {};
  xiaozhi_wire::SocketMessage<XIAO_SOCKET_LIMIT> message;
};

const char *xiaozhiJsonString(cJSON *object, const char *key) {
  const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
  return cJSON_IsString(item) && item->valuestring ? item->valuestring : "";
}

void postXiaoOpus(const uint8_t *audio, size_t length, int rate, int frameMs) {
  if (!audio || !length || length > xiaozhi_wire::opusLimit) return;
  XiaoMessage message = {XiaoEvent::Opus};
  message.bytes = length;
  message.rate = rate;
  message.frameMs = frameMs;
  memcpy(message.data, audio, length);
  if (xQueueSend(xiaoDown, &message, pdMS_TO_TICKS(60)) != pdTRUE) xiaoQueueFailed = true;
}

void receiveXiaoJson(cJSON *json) {
  const char *type = xiaozhiJsonString(json, "type");
  const char *text = xiaozhiJsonString(json, "text");
  if (!strcmp(type, "stt") && text[0]) {
    postXiao(XiaoEvent::UserText, text);
  } else if (!strcmp(type, "llm")) {
    const char *emotion = xiaozhiJsonString(json, "emotion");
    if (emotion[0]) postXiao(XiaoEvent::Emotion, emotion);
  } else if (!strcmp(type, "tts")) {
    const char *state = xiaozhiJsonString(json, "state");
    if (!strcmp(state, "start")) postXiao(XiaoEvent::Speaking);
    else if (!strcmp(state, "stop")) postXiao(XiaoEvent::Finished);
    else if (!strcmp(state, "sentence_start") && text[0]) postXiao(XiaoEvent::AssistantText, text);
  } else if (!strcmp(type, "alert")) {
    const char *message = xiaozhiJsonString(json, "message");
    postXiao(XiaoEvent::Failed, message[0] ? message : "小智服务返回错误");
  }
}

void receiveXiaoMessage(XiaoSocket &socket) {
  const auto &wire = socket.message;
  if (wire.opcode == 2) {
    const uint8_t *audio = nullptr;
    size_t length = 0;
    if (!socket.hello || !xiaozhi_wire::unpack(socket.version, wire.data, wire.used, audio, length)) {
      Serial.printf("[Xiaozhi] Bad Opus packet (v%d, length=%u)\n", socket.version,
                    static_cast<unsigned>(wire.used));
      return;
    }
    postXiaoOpus(audio, length, socket.rate, socket.frameMs);
    return;
  }
  std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(
    cJSON_ParseWithLength(reinterpret_cast<const char *>(wire.data), wire.used),
    cJSON_Delete);
  if (!json) return;
  const char *type = xiaozhiJsonString(json.get(), "type");
  if (!strcmp(type, "hello") && !socket.hello) {
    if (strcmp(xiaozhiJsonString(json.get(), "transport"), "websocket")) {
      socket.badHello = true;
      return;
    }
    const cJSON *params = cJSON_GetObjectItem(json.get(), "audio_params");
    const cJSON *sample = cJSON_GetObjectItem(params, "sample_rate");
    if (cJSON_IsNumber(sample)) {
      const int rate = sample->valueint;
      if (rate == 8000 || rate == 12000 || rate == 16000 || rate == 24000 || rate == 48000)
        socket.rate = rate;
    }
    const cJSON *duration = cJSON_GetObjectItem(params, "frame_duration");
    if (cJSON_IsNumber(duration)) {
      const int ms = duration->valueint;
      if (ms == 5 || ms == 10 || ms == 20 || ms == 40 || ms == 60 || ms == 80 || ms == 100 || ms == 120)
        socket.frameMs = ms;
    }
    strlcpy(socket.session, xiaozhiJsonString(json.get(), "session_id"), sizeof(socket.session));
    Serial.printf("[Xiaozhi] Server hello: %d Hz, %d ms\n", socket.rate, socket.frameMs);
    socket.hello = true;
  } else {
    receiveXiaoJson(json.get());
  }
}

void xiaozhiSocketEvent(void *context, esp_event_base_t, int32_t event, void *data) {
  auto &socket = *static_cast<XiaoSocket *>(context);
  const auto *frame = static_cast<const esp_websocket_event_data_t *>(data);
  if (event == WEBSOCKET_EVENT_CONNECTED) {
    socket.connected = true;
    return;
  }
  if (event == WEBSOCKET_EVENT_ERROR || event == WEBSOCKET_EVENT_DISCONNECTED ||
      event == WEBSOCKET_EVENT_CLOSED || event == WEBSOCKET_EVENT_FINISH) {
    if (frame) {
      const auto &error = frame->error_handle;
      if (error.esp_ws_handshake_status_code >= 300) socket.httpStatus = error.esp_ws_handshake_status_code;
      if (error.error_type == WEBSOCKET_ERROR_TYPE_TCP_TRANSPORT) {
        if (error.esp_tls_cert_verify_flags) socket.certificateFlags = error.esp_tls_cert_verify_flags;
        Serial.printf("[Xiaozhi] Transport: HTTP %d, TLS 0x%x, cert 0x%x, errno %d\n",
                      error.esp_ws_handshake_status_code, error.esp_tls_stack_err,
                      error.esp_tls_cert_verify_flags, error.esp_transport_sock_errno);
      }
      if (frame->close_status_code) Serial.printf("[Xiaozhi] Close code %d\n", frame->close_status_code);
    }
    // The library posts ERROR before it populates the final transport error.
    // DISCONNECTED or FINISH publishes the final state to the worker.
    if (event == WEBSOCKET_EVENT_ERROR) return;
    socket.closed = true;
    return;
  }
  if (event != WEBSOCKET_EVENT_DATA || !frame || xiaoCancel) return;
  const auto result = socket.message.append(frame->op_code, frame->fin, frame->payload_offset,
    frame->payload_len, frame->data_ptr, frame->data_len);
  if (result == xiaozhi_wire::SocketResult::Complete) {
    receiveXiaoMessage(socket);
  } else if (result == xiaozhi_wire::SocketResult::Invalid) {
    Serial.printf("[Xiaozhi] Invalid WebSocket frame (opcode=%u, offset=%d, length=%d, bytes=%d)\n",
                  frame->op_code, frame->payload_offset, frame->payload_len, frame->data_len);
  }
}

bool sendXiaozhiListen(esp_websocket_client_handle_t client,
                      const char *session, const char *state) {
  std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(cJSON_CreateObject(), cJSON_Delete);
  if (!json) return false;
  cJSON_AddStringToObject(json.get(), "type", "listen");
  cJSON_AddStringToObject(json.get(), "session_id", session);
  cJSON_AddStringToObject(json.get(), "state", state);
  if (!strcmp(state, "start")) cJSON_AddStringToObject(json.get(), "mode", "manual");
  std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_PrintUnformatted(json.get()), cJSON_free);
  if (!text) return false;
  const int length = strlen(text.get());
  return esp_websocket_client_send_text(client, text.get(), length,
    pdMS_TO_TICKS(700)) == length;
}

bool cleanXiaozhiString(const String &value, size_t capacity) {
  if (value.length() >= capacity) return false;
  for (size_t i = 0; i < value.length(); ++i) {
    if (static_cast<uint8_t>(value[i]) <= 0x20) return false;
  }
  return true;
}

bool validXiaozhiUrl(const String &url) {
  const int start = url.startsWith("wss://") ? 6 : url.startsWith("ws://") ? 5 : 0;
  int end = url.indexOf('/', start);
  if (end < 0) end = url.length();
  return start && end > start && cleanXiaozhiString(url, sizeof(XiaozhiConfig::url)) &&
         url.substring(start, end).indexOf('@') < 0;
}

bool getXiaozhiService(const XiaozhiConfig &config, XiaozhiActivationClient::Info &info) {
  XiaozhiActivationClient service;
  if (config.url[0]) {
    const auto result = service.readIds(info);
    if (result != ESP_OK) {
      Serial.printf("[Xiaozhi] Read device identity: %s\n", esp_err_to_name(result));
      postXiao(XiaoEvent::Failed, "无法读取设备身份");
      return false;
    }
    info.websocket_url = config.url;
    info.websocket_token = config.token;
    info.websocket_version = config.version;
    return true;
  }
  postXiao(XiaoEvent::Status, "正在获取小智服务配置");
  const uint32_t started = millis();
  while (!xiaoCancel && millis() - started < 120000) {
    const auto result = service.fetchInfo(info);
    if (xiaoCancel) return false;
    Serial.printf("[Xiaozhi] Configuration: %s, HTTP %d\n", esp_err_to_name(result), info.http_status);
    if (result != ESP_OK) {
      char message[104];
      if (info.http_status >= 300) snprintf(message, sizeof(message), "获取服务配置失败（HTTP %d）", info.http_status);
      else if (result == ESP_ERR_INVALID_RESPONSE) strlcpy(message, "小智服务配置格式无效", sizeof(message));
      else if (WiFi.status() != WL_CONNECTED) strlcpy(message, "Wi-Fi 已断开", sizeof(message));
      else if (time(nullptr) <= 1700000000) strlcpy(message, "系统时间未同步，连接服务失败", sizeof(message));
      else strlcpy(message, "获取服务配置失败，请检查网络", sizeof(message));
      postXiao(XiaoEvent::Failed, message);
      return false;
    }
    if (info.state == XiaozhiActivationClient::BindingState::Bound) {
      if (info.has_mqtt_config || info.has_websocket_config) return true;
      postXiao(XiaoEvent::Failed, "小智服务未提供可用的语音连接配置");
      return false;
    }
    postXiao(XiaoEvent::Bind, info.code.c_str());
    if (!info.challenge.empty()) {
      int status = 0;
      const esp_err_t activate = service.activate(info, status);
      if (xiaoCancel) return false;
      Serial.printf("[Xiaozhi] Activation: %s, HTTP %d\n", esp_err_to_name(activate), status);
      if (activate != ESP_OK && activate != ESP_ERR_TIMEOUT && status != 404) {
        char message[80];
        if (status) snprintf(message, sizeof(message), "小智设备绑定失败（HTTP %d）", status);
        else strlcpy(message, "小智设备绑定请求失败", sizeof(message));
        postXiao(XiaoEvent::Failed, message);
        return false;
      }
      if (activate == ESP_OK) {
        postXiao(XiaoEvent::Status, "设备已绑定，正在刷新配置");
        continue;
      }
    }
    for (int n = 0; n < 25 && !xiaoCancel; ++n) vTaskDelay(pdMS_TO_TICKS(120));
  }
  if (!xiaoCancel) postXiao(XiaoEvent::Failed, "设备绑定超时，请重试");
  return false;
}

void runXiaozhiSocket(const XiaozhiActivationClient::Info &info) {
  if (xiaoCancel) return;
  const String url(info.websocket_url.c_str());
  const String token(info.websocket_token.c_str());
  if (!validXiaozhiUrl(url) || info.websocket_version < 1 || info.websocket_version > 3 ||
      token.indexOf('\r') >= 0 || token.indexOf('\n') >= 0 ||
      (!token.isEmpty() && !url.startsWith("wss://"))) {
    postXiao(XiaoEvent::Failed, "小智服务地址或协议版本无效");
    return;
  }
  std::unique_ptr<XiaoSocket> state(new (std::nothrow) XiaoSocket);
  if (!state) { postXiao(XiaoEvent::Failed, "语音内存不足"); return; }
  state->version = info.websocket_version;
  String headers = "Protocol-Version: " + String(state->version) + "\r\n";
  headers += "Device-Id: " + String(info.device_id.c_str()) + "\r\n";
  headers += "Client-Id: " + String(info.client_id.c_str()) + "\r\n";
  if (!token.isEmpty()) {
    headers += "Authorization: ";
    if (token.indexOf(' ') < 0) headers += "Bearer ";
    headers += token + "\r\n";
  }
  esp_websocket_client_config_t config = {};
  config.uri = url.c_str();
  config.headers = headers.c_str();
  config.crt_bundle_attach = url.startsWith("wss://") ? esp_crt_bundle_attach : nullptr;
  config.disable_auto_reconnect = true;
  config.network_timeout_ms = 5000;
  config.buffer_size = 2048;
  config.task_stack = 8192;
  postXiao(XiaoEvent::Status, "正在建立语音连接");
  esp_websocket_client_handle_t client = esp_websocket_client_init(&config);
  if (!client) { postXiao(XiaoEvent::Failed, "无法创建语音连接"); return; }
  auto result = esp_websocket_register_events(client, WEBSOCKET_EVENT_ANY, xiaozhiSocketEvent, state.get());
  if (result == ESP_OK) result = esp_websocket_client_start(client);
  bool ok = result == ESP_OK;
  const char *failure = "语音连接未建立，请检查网络";
  if (!ok) Serial.printf("[Xiaozhi] Start WebSocket: %s\n", esp_err_to_name(result));
  uint32_t start = millis();
  while (ok && !state->connected && !state->closed && !xiaoCancel && millis() - start < 6000)
    vTaskDelay(pdMS_TO_TICKS(20));
  ok = ok && state->connected && !state->closed && !xiaoCancel;
  if (ok) {
    postXiao(XiaoEvent::Status, "正在等待小智握手");
    char hello[232];
    const int len = snprintf(hello, sizeof(hello),
      "{\"type\":\"hello\",\"version\":%d,\"transport\":\"websocket\","
      "\"audio_params\":{\"format\":\"opus\",\"sample_rate\":16000,"
      "\"channels\":1,\"frame_duration\":%d}}", state->version, XIAO_FRAME_MS);
    ok = esp_websocket_client_send_text(client, hello, len, pdMS_TO_TICKS(1500)) == len;
    failure = ok ? "小智握手超时，请检查协议版本" : "小智握手发送失败";
    start = millis();
    while (ok && !state->hello && !state->badHello && !state->closed && !xiaoCancel && millis() - start < 10000)
      vTaskDelay(pdMS_TO_TICKS(20));
    if (state->badHello) failure = "小智握手返回的传输协议无效";
    else if (state->closed) failure = "小智在握手时断开了连接";
    ok = ok && state->hello && !state->closed && !xiaoCancel;
    if (ok) {
      ok = sendXiaozhiListen(client, state->session, "start");
      failure = ok ? "小智连接已断开，请重试" : "开始录音指令发送失败";
    }
  }
  if (ok) postXiao(XiaoEvent::Ready);
  bool stopped = false;
  unsigned packets = 0;
  while (ok && !state->closed && !xiaoCancel && !xiaoQueueFailed) {
    XiaoPacket packet;
    if (xQueueReceive(xiaoUp, &packet, pdMS_TO_TICKS(30)) == pdTRUE) {
      uint8_t *audio = packet.data + 16;
      const size_t header = xiaozhi_wire::headerSize(state->version);
      xiaozhi_wire::writeHeader(state->version, audio - header, packet.bytes, millis());
      const size_t length = header + packet.bytes;
      ok = esp_websocket_client_send_bin(client, reinterpret_cast<char *>(audio - header),
                                        length, pdMS_TO_TICKS(1000)) == static_cast<int>(length);
      if (ok) ++packets;
      else failure = "录音上传失败，请检查网络";
    } else if (xiaoStopCapture && !stopped && uxQueueMessagesWaiting(xiaoUp) == 0) {
      stopped = true;
      ok = sendXiaozhiListen(client, state->session, "stop");
      if (ok) {
        Serial.printf("[Xiaozhi] Submitted %u Opus packets\n", packets);
        postXiao(XiaoEvent::CaptureSent);
      } else failure = "结束录音指令发送失败";
    }
  }
  esp_websocket_client_destroy(client);
  if (!xiaoCancel && !xiaoQueueFailed) {
    char status[96];
    const int httpStatus = state->httpStatus;
    if (httpStatus == 401 || httpStatus == 403) {
      snprintf(status, sizeof(status), "语音服务拒绝认证（HTTP %d）", httpStatus);
      failure = status;
    } else if (httpStatus >= 300) {
      snprintf(status, sizeof(status), "语音连接未建立（HTTP %d）", httpStatus);
      failure = status;
    } else if (state->certificateFlags) {
      failure = "语音证书验证失败，请检查系统时间";
    }
    postXiao(XiaoEvent::Failed, failure);
  }
}

#include "clock_xiaozhi_mqtt.inc"

void xiaozhiWorker(void *context) {
  {
    std::unique_ptr<XiaozhiConfig> config(static_cast<XiaozhiConfig *>(context));
    XiaozhiActivationClient::Info info;
    if (getXiaozhiService(*config, info)) {
      if (!config->url[0] && info.has_mqtt_config) runXiaozhiMqtt(info);
      else runXiaozhiSocket(info);
    }
  }
  xiaoWorkerActive = false;
  vTaskDelete(nullptr);
}
