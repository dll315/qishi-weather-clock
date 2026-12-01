// Wi-Fi portal, web API, uploads and preferences.
// Included once by 08_LVGL_Clock.ino inside its private namespace.

bool networkSettingsQueued = false;
bool queuedWifiEnabled = false;
bool queuedHotspotEnabled = false;
uint32_t networkSettingsDueAt = 0;
uint32_t wifiConnectionStartedAt = 0;
uint32_t lastHotspotHealthCheck = 0;
constexpr uint32_t HOTSPOT_HEALTH_CHECK_MS = 3000;
const IPAddress HOTSPOT_MASK(255, 255, 255, 0);

void startWebServer();
void stopWebServer();

struct NearbyWifi { String name; int32_t rssi; bool secured; };
NearbyWifi nearbyWifi[12];
uint8_t nearbyWifiCount = 0;
bool nearbyScanRunning = false;
bool nearbyScanRestoreSta = false;
bool nearbyScanFailed = false;
uint32_t nearbyScanStartedAt = 0;

void finishNearbyWifiScan() {
  WiFi.scanDelete();
  nearbyScanRunning = false;
  if (nearbyScanRestoreSta) WiFi.enableSTA(false);
  nearbyScanRestoreSta = false;
}

void cancelNearbyWifiScan() {
  if (!nearbyScanRunning) return;
  esp_wifi_scan_stop();
  nearbyScanFailed = true;
  finishNearbyWifiScan();
}

void serviceNearbyWifiScan() {
  if (!nearbyScanRunning) return;
  const int16_t result = WiFi.scanComplete();
  if (result == WIFI_SCAN_RUNNING && millis() - nearbyScanStartedAt < 8000) return;
  if (result < 0) {
    cancelNearbyWifiScan();
    return;
  }
  for (int i = 0; i < result && nearbyWifiCount < std::size(nearbyWifi); ++i) {
    const String name = WiFi.SSID(i);
    if (name.isEmpty() || name.length() > 32) continue;
    bool duplicate = false;
    for (uint8_t j = 0; j < nearbyWifiCount; ++j) duplicate |= name == nearbyWifi[j].name;
    if (duplicate) continue;
    nearbyWifi[nearbyWifiCount++] = {name, WiFi.RSSI(i), WiFi.encryptionType(i) != WIFI_AUTH_OPEN};
  }
  finishNearbyWifiScan();
}

void sendNearbyWifiScan() {
  String reply = String("{\"busy\":") + (nearbyScanRunning ? "true" : "false") +
    ",\"failed\":" + (nearbyScanFailed ? "true" : "false") + ",\"networks\":[";
  for (uint8_t i = 0; i < nearbyWifiCount; ++i) {
    if (i) reply += ",";
    const auto &network = nearbyWifi[i];
    reply += "{\"ssid\":\"" + jsonEscape(network.name) + "\",\"rssi\":" + String(network.rssi) +
             ",\"secured\":" + (network.secured ? "true" : "false") + "}";
  }
  reply += "]}";
  server.send(200, "application/json; charset=utf-8", reply);
}

void startNearbyWifiScan() {
  if (nearbyScanRunning) { sendNearbyWifiScan(); return; }
  if (wifiConnectionPending || networkSettingsQueued || xiaozhiAudioOwned()) {
    server.send(409, "text/plain; charset=utf-8", "网络正在连接或语音对话中，请稍后扫描");
    return;
  }
  if (nearbyScanStartedAt && millis() - nearbyScanStartedAt < 4000) { sendNearbyWifiScan(); return; }
  markUserActivity();
  nearbyWifiCount = 0;
  nearbyScanFailed = false;
  nearbyScanRestoreSta = (WiFi.getMode() & WIFI_MODE_STA) == 0;
  nearbyScanStartedAt = millis();
  nearbyScanRunning = WiFi.scanNetworks(true, false, false, 105) == WIFI_SCAN_RUNNING;
  if (!nearbyScanRunning) {
    nearbyScanFailed = true;
    finishNearbyWifiScan();
  }
  sendNearbyWifiScan();
}

void ensureConfigPassphrase() {
  if (configPassphrase[0]) return;
  constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  uint8_t randomBytes[sizeof(configPassphrase) - 1];
  esp_fill_random(randomBytes, sizeof(randomBytes));
  for (size_t i = 0; i < sizeof(randomBytes); ++i)
    configPassphrase[i] = alphabet[randomBytes[i] % (sizeof(alphabet) - 1)];
}

bool managementRequestFromHotspot(WebServer &request) {
  if (!portalActive) return false;
  const IPAddress hotspotIp = WiFi.softAPIP();
  const NetworkClient &client = request.client();
  if (client.localIP() != hotspotIp ||
      (wifiUserEnabled && WiFi.status() == WL_CONNECTED &&
       WiFi.localIP() == hotspotIp)) return false;

  // Only stations associated with this hotspot and assigned an AP lease are
  // eligible for passwordless management.
  wifi_sta_list_t associatedStations{};
  wifi_sta_mac_ip_list_t stationsWithIp{};
  if (esp_wifi_ap_get_sta_list(&associatedStations) != ESP_OK ||
      !associatedStations.num ||
      esp_wifi_ap_get_sta_list_with_ip(&associatedStations, &stationsWithIp) != ESP_OK)
    return false;
  const IPAddress remoteIp = client.remoteIP();
  for (int i = 0; i < stationsWithIp.num; ++i)
    if (stationsWithIp.sta[i].ip.addr && remoteIp == IPAddress(stationsWithIp.sta[i].ip.addr))
      return true;
  return false;
}

bool managementRequestAllowed(WebServer &request) {
  if (managementRequestFromHotspot(request)) return true;
  if (!configPassphrase[0]) return false;
  return request.authenticate([](HTTPAuthMethod mode, String username, String[]) -> String * {
    if (mode != DIGEST_AUTH || !username.equalsConstantTime("clock")) return nullptr;
    return new (std::nothrow) String(configPassphrase);
  });
}

bool hotspotOverlapsSta(IPAddress address) {
  if (!wifiUserEnabled || WiFi.status() != WL_CONNECTED) return false;
  const uint32_t mask = static_cast<uint32_t>(WiFi.subnetMask()) &
                        static_cast<uint32_t>(HOTSPOT_MASK);
  return mask && (static_cast<uint32_t>(WiFi.localIP()) & mask) ==
                 (static_cast<uint32_t>(address) & mask);
}

IPAddress configHotspotAddress() {
  const IPAddress candidates[] = {IPAddress(192, 168, 4, 1), IPAddress(192, 168, 49, 1),
                                  IPAddress(10, 42, 0, 1)};
  for (const IPAddress &address : candidates) {
    if (!hotspotOverlapsSta(address)) return address;
  }
  return IPAddress(172, 23, 16, 1);
}

void startConfigPortal() {
  if (portalActive) return;
  Serial.println("Starting configuration AP...");
  const uint64_t chipId = (ESP.getEfuseMac() >> 24) & 0xFFFFFFULL;
  // This open network has its own name so phones do not reuse the old WPA2
  // profile saved for AMOLED-Clock.
  snprintf(apSsid, sizeof(apSsid), "AMOLED-Setup-%06llX", chipId);
  const IPAddress address = configHotspotAddress();
  const IPAddress leaseStart(address[0], address[1], address[2], 10);
  const bool staConnected = wifiUserEnabled && WiFi.status() == WL_CONNECTED;
  const int channel = staConnected ? WiFi.channel() : 1;
  if (!WiFi.softAP(apSsid, nullptr, channel > 0 ? channel : 1) ||
      !WiFi.softAPConfig(address, address, HOTSPOT_MASK, leaseStart, address)) {
    WiFi.enableAP(false);
    Serial.println("Unable to start configuration AP or DHCP");
    return;
  }
  if (!staConnected) WiFi.softAPbandwidth(WIFI_BW_HT20);
  if (!dnsServer.start(53, "*", address))
    Serial.println("Configuration AP DNS unavailable; use the displayed IP");
  portalActive = true;
  Serial.printf("Configuration AP: %s, http://%s, channel %d\n",
                apSsid, address.toString().c_str(), WiFi.channel());
}

void stopConfigPortal() {
  if (!portalActive) return;
  dnsServer.stop();
  portalActive = false;
  WiFi.enableAP(false);
  Serial.println("Configuration AP stopped");
}

void startSavedWifi() {
  if (savedSsid.isEmpty() || wifiConnectionPending || nearbyScanRunning || WiFi.status() == WL_CONNECTED) return;
  Serial.printf("Connecting to saved Wi-Fi: %s\n", savedSsid.c_str());
  if (!WiFi.enableSTA(true)) return;
  WiFi.setSleep(false);
  WiFi.begin(savedSsid.c_str(), savedPassword.c_str());
  wifiConnectionPending = true;
  wifiConnectionStartedAt = millis();
}

void stopStaTimeSync() {
  if (esp_sntp_enabled()) esp_sntp_stop();
  ntpStarted = rtcCalibratedThisBoot;
  ntpSyncPending = false;
}

void updateWebServerState() {
  if (portalActive || (wifiUserEnabled && WiFi.status() == WL_CONNECTED)) {
    startWebServer();
  } else {
    stopWebServer();
  }
}

void resumeClockNetwork() {
  if (hotspotUserEnabled) startConfigPortal();
  if (wifiUserEnabled) startSavedWifi();
  if (!wifiUserEnabled && (WiFi.getMode() & WIFI_MODE_STA)) {
    stopStaTimeSync();
    wifiConnectionPending = false;
    WiFi.enableSTA(false);
  }
  if (!hotspotUserEnabled) stopConfigPortal();
  updateWebServerState();
  updateNetworkLabels();
  updateWifiSetupPage();
}

void queueClockNetworkSettings(bool wifi, bool hotspot, uint32_t delayMs) {
  queuedWifiEnabled = wifi;
  queuedHotspotEnabled = hotspot;
  networkSettingsDueAt = millis() + delayMs;
  networkSettingsQueued = true;
}

void toggleClockNetworkInterface(bool hotspot) {
  bool wifi = networkSettingsQueued ? queuedWifiEnabled : wifiUserEnabled;
  bool ap = networkSettingsQueued ? queuedHotspotEnabled : hotspotUserEnabled;
  if (hotspot) ap = !ap;
  else wifi = !wifi;
  queueClockNetworkSettings(wifi, ap, 50);
}

void saveClockNetworkSettings() {
  if (!networkSettingsQueued) return;
  networkSettingsQueued = false;
  if (wifiUserEnabled != queuedWifiEnabled) preferences.putBool("wifi_on", queuedWifiEnabled);
  if (hotspotUserEnabled != queuedHotspotEnabled || !preferences.isKey("ap_on"))
    preferences.putBool("ap_on", queuedHotspotEnabled);
  wifiUserEnabled = queuedWifiEnabled;
  hotspotUserEnabled = queuedHotspotEnabled;
}

void suspendClockNetwork() {
  cancelNearbyWifiScan();
  saveClockNetworkSettings();
  stopStaTimeSync();
  dnsServer.stop();
  stopWebServer();
  portalActive = false;
  wifiConnectionPending = false;
  WiFi.mode(WIFI_OFF);
}

void serviceClockNetwork() {
  if (lowPowerWeatherStandby) return;
  const uint32_t now = millis();
  serviceNearbyWifiScan();
  if (networkSettingsQueued &&
      static_cast<int32_t>(now - networkSettingsDueAt) >= 0) {
    cancelNearbyWifiScan();
    saveClockNetworkSettings();
    resumeClockNetwork();
  }
  if (wifiConnectionPending) {
    if (WiFi.status() == WL_CONNECTED) {
      wifiConnectionPending = false;
      startNtp();
      updateWebServerState();
      updateNetworkLabels();
      updateWifiSetupPage();
    } else if (now - wifiConnectionStartedAt >= WIFI_CONNECT_TIMEOUT_MS) {
      wifiConnectionPending = false;
      Serial.println("Saved Wi-Fi connection timed out");
      updateNetworkLabels();
      updateWifiSetupPage();
    }
  }
  if (wifiUserEnabled && !wifiConnectionPending && !nearbyScanRunning &&
      WiFi.status() != WL_CONNECTED && now - wifiConnectionStartedAt >= 30000)
    startSavedWifi();
  if (hotspotUserEnabled && now - lastHotspotHealthCheck >= HOTSPOT_HEALTH_CHECK_MS) {
    lastHotspotHealthCheck = now;
    if (portalActive && (!(WiFi.getMode() & WIFI_MODE_AP) || !WiFi.softAPIP() ||
                         hotspotOverlapsSta(WiFi.softAPIP())))
      stopConfigPortal();
    if (!portalActive) {
      startConfigPortal();
      updateNetworkLabels();
      updateWifiSetupPage();
    }
  }
  updateWebServerState();
  if (webServerStarted) server.handleClient();
  if (portalActive) dnsServer.processNextRequest();
}

void redirectToPortal() {
  server.sendHeader("Location", managementRequestFromHotspot(server)
                                ? "http://" + WiFi.softAPIP().toString() + "/" : "/", true);
  server.send(302, "text/plain", "");
}

void handleStatus() {
  const bool connected = wifiUserEnabled && WiFi.status() == WL_CONNECTED;
  String json = F("{\"connected\":");
  json += connected ? F("true") : F("false");
  json += F(",\"ssid\":\"");
  json += jsonEscape(connected ? WiFi.SSID() : savedSsid);
  json += F("\",\"ip\":\"");
  json += connected ? WiFi.localIP().toString() : String();
  json += F("\",\"portal\":");
  json += portalActive ? F("true") : F("false");
  json += F(",\"wifi_enabled\":");
  json += wifiUserEnabled ? F("true") : F("false");
  json += F(",\"ap_enabled\":");
  json += hotspotUserEnabled ? F("true") : F("false");
  json += F(",\"ap_ssid\":\"");
  json += jsonEscape(apSsid);
  json += F("\",\"ap_ip\":\"");
  json += portalActive ? WiFi.softAPIP().toString() : String();
  json += F("\",\"ap_clients\":");
  json += String(portalActive ? WiFi.softAPgetStationNum() : 0);
  json += F(",\"time_synced\":");
  json += timeSynced ? F("true") : F("false");
  json += F(",\"has_image\":");
  json += imageCount ? F("true") : F("false");
  json += F(",\"image_count\":");
  json += String(imageCount);
  json += F(",\"font\":");
  json += String(clockFontIndex);
  json += F(",\"night_start\":");
  json += String(nightStartMinute);
  json += F(",\"night_end\":");
  json += String(nightEndMinute);
  json += F(",\"idle_minutes\":");
  json += String(idleSleepMinutes);
  json += F(",\"idle_enabled\":");
  json += idleSleepEnabled ? F("true") : F("false");
  json += F(",\"sleep_show_time\":");
  json += sleepTimeDisplayEnabled ? F("true") : F("false");
  json += F(",\"weather_host\":\"");
  json += jsonEscape(weatherApiHost);
  json += F("\",\"weather_key_set\":");
  json += weatherApiKey.isEmpty() ? F("false") : F("true");
  json += F(",\"weather_location\":\"");
  json += jsonEscape(weatherLocation);
  json += F("\",\"weather_auto_location\":");
  json += weatherAutoLocationEnabled ? F("true") : F("false");
  json += F(",\"weather_location_source\":\"");
  json += WeatherWallpaper::weatherLocationSource();
  json += '"';
  char resolvedCity[sizeof(WeatherWallpaper::resolvedWeatherCity)]{};
  char resolvedTimezone[sizeof(WeatherWallpaper::resolvedWeatherTimezone)]{};
  portENTER_CRITICAL(&WeatherWallpaper::stateMux);
  strlcpy(resolvedCity, WeatherWallpaper::resolvedWeatherCity,
          sizeof(resolvedCity));
  strlcpy(resolvedTimezone, WeatherWallpaper::resolvedWeatherTimezone,
          sizeof(resolvedTimezone));
  portEXIT_CRITICAL(&WeatherWallpaper::stateMux);
  json += F(",\"weather_city\":\"");
  json += jsonEscape(resolvedCity);
  json += F("\",\"weather_timezone\":\"");
  json += jsonEscape(resolvedTimezone);
  json += F("\",\"album_auto\":");
  json += albumAutoSwitchEnabled ? F("true") : F("false");
  json += F(",\"album_minutes\":");
  json += String(albumSwitchMinutes);
  json += F(",\"album_limit\":");
  json += String(albumImageLimit);
  json += F(",\"album_capacity\":");
  json += String(IMAGE_SLOT_COUNT);
  json += F(",\"album_revision\":");
  json += String(imageAlbumRevision);
  json += F(",\"weather_auto\":");
  json += weatherAutoSwitchEnabled ? F("true") : F("false");
  json += F(",\"weather_follow\":");
  json += weatherWallpaperFollowEnabled ? F("true") : F("false");
  json += F(",\"weather_minutes\":");
  json += String(weatherSwitchMinutes);
  json += '}';
  server.send(200, "application/json; charset=utf-8", json);
}

bool parseClockMinute(const String &value, uint16_t &minuteOfDay) {
  if (value.length() != 5 || value[2] != ':' ||
      !isDigit(value[0]) || !isDigit(value[1]) ||
      !isDigit(value[3]) || !isDigit(value[4])) return false;
  const uint8_t hour = (value[0] - '0') * 10 + value[1] - '0';
  const uint8_t minute = (value[3] - '0') * 10 + value[4] - '0';
  if (hour > 23 || minute > 59) return false;
  minuteOfDay = hour * 60U + minute;
  return true;
}

void handleSleepSettings() {
  uint16_t startMinute;
  uint16_t endMinute;
  const bool enabled = server.arg("idle_enabled") == "1";
  const bool showTime = server.hasArg("show_time")
                          ? server.arg("show_time") == "1"
                          : sleepTimeDisplayEnabled;
  const long idleMinutes = server.arg("idle_minutes").toInt();
  if (!parseClockMinute(server.arg("night_start"), startMinute) ||
      !parseClockMinute(server.arg("night_end"), endMinute) ||
      startMinute == endMinute || idleMinutes < MIN_IDLE_SLEEP_MINUTES ||
      idleMinutes > MAX_IDLE_SLEEP_MINUTES) {
    server.send(400, "text/plain; charset=utf-8", "休眠时长或夜间时段无效");
    return;
  }
  nightStartMinute = startMinute;
  nightEndMinute = endMinute;
  idleSleepEnabled = enabled;
  sleepTimeDisplayEnabled = showTime;
  idleSleepMinutes = static_cast<uint16_t>(idleMinutes);
  preferences.putUShort("night_start", nightStartMinute);
  preferences.putUShort("night_end", nightEndMinute);
  preferences.putUShort("idle_minutes", idleSleepMinutes);
  preferences.putBool("idle_on", idleSleepEnabled);
  preferences.putBool("sleep_clock", sleepTimeDisplayEnabled);
  markUserActivity();
  server.send(200, "text/plain; charset=utf-8",
              idleSleepEnabled ? "无操作休眠设置已保存" : "无操作休眠已关闭");
}

bool validCoordinate(const String &text, double minimum, double maximum) {
  if (text.isEmpty()) return false;
  char *end = nullptr;
  const double value = strtod(text.c_str(), &end);
  return end && *end == '\0' && value >= minimum && value <= maximum;
}

void handleWeatherSettings() {
  String host = server.arg("host");
  String key = server.arg("key");
  String latitude = server.arg("latitude");
  String longitude = server.arg("longitude");
  const bool automatic = server.arg("auto_location") == "1";
  host.trim();
  key.trim();
  latitude.trim();
  longitude.trim();
  host.replace("https://", "");
  host.replace("http://", "");
  while (host.endsWith("/")) host.remove(host.length() - 1);
  if (key.isEmpty() && host.equalsIgnoreCase(weatherApiHost)) key = weatherApiKey;
  const bool haveManualCoordinates = !latitude.isEmpty() || !longitude.isEmpty();
  if (host.isEmpty() || host.length() > 96 || key.isEmpty() ||
      key.length() > 128 || (!automatic && !haveManualCoordinates) ||
      (haveManualCoordinates &&
       (!validCoordinate(latitude, -90.0, 90.0) ||
        !validCoordinate(longitude, -180.0, 180.0)))) {
    server.send(400, "text/plain; charset=utf-8", "天气 API 参数无效");
    return;
  }
  weatherApiHost = host;
  weatherApiKey = key;
  weatherAutoLocationEnabled = automatic;
  if (haveManualCoordinates)
    weatherLocation = longitude + ',' + latitude;
  else
    weatherLocation.clear();
  preferences.putString("weather_host", weatherApiHost);
  preferences.putString("weather_key", weatherApiKey);
  preferences.putString("weather_loc", weatherLocation);
  preferences.putBool("weather_geo", weatherAutoLocationEnabled);
  refreshWeatherConfiguration();
  markUserActivity();
  server.send(200, "text/plain; charset=utf-8", "天气配置已保存，正在刷新");
}

void handleBackgroundSwitchSettings() {
  const long albumMinutes = server.arg("album_minutes").toInt();
  const long albumLimit = server.hasArg("album_limit")
                            ? server.arg("album_limit").toInt()
                            : albumImageLimit;
  const long weatherMinutes = server.arg("weather_minutes").toInt();
  if (albumMinutes < MIN_BACKGROUND_SWITCH_MINUTES ||
      albumMinutes > MAX_BACKGROUND_SWITCH_MINUTES ||
      albumLimit < 1 || albumLimit > IMAGE_SLOT_COUNT ||
      albumLimit < imageCount ||
      weatherMinutes < MIN_BACKGROUND_SWITCH_MINUTES ||
      weatherMinutes > MAX_BACKGROUND_SWITCH_MINUTES) {
    server.send(400, "text/plain; charset=utf-8",
                albumLimit < imageCount
                  ? "相册上限不能小于当前图片数；请先清空相册"
                  : "自动切换间隔或相册上限无效");
    return;
  }
  albumAutoSwitchEnabled = server.arg("album_auto") == "1";
  weatherAutoSwitchEnabled = server.arg("weather_auto") == "1";
  weatherWallpaperFollowEnabled = server.hasArg("weather_follow")
                                    ? server.arg("weather_follow") == "1"
                                    : weatherWallpaperFollowEnabled;
  albumSwitchMinutes = static_cast<uint16_t>(albumMinutes);
  albumImageLimit = static_cast<uint8_t>(albumLimit);
  weatherSwitchMinutes = static_cast<uint16_t>(weatherMinutes);
  nextAlbumAutoSwitchAt = 0;
  WeatherWallpaper::nextRandomizeAtMs = 0;
  preferences.putBool("album_auto", albumAutoSwitchEnabled);
  preferences.putUShort("album_mins", albumSwitchMinutes);
  preferences.putUChar("album_limit", albumImageLimit);
  preferences.putBool("weather_auto", weatherAutoSwitchEnabled);
  preferences.putBool("weather_follow", weatherWallpaperFollowEnabled);
  preferences.putUShort("weather_mins", weatherSwitchMinutes);
  WeatherWallpaper::applyWallpaperFollowSetting();
  markUserActivity();
  server.send(200, "text/plain; charset=utf-8", "背景自动切换设置已保存");
}

void handleSave() {
  markUserActivity();
  const String ssid = server.arg("ssid");
  const String password = server.arg("password");
  const String tz = server.arg("tz");
  if (ssid.isEmpty() || ssid.length() > 32 || password.length() > 64 || tz.isEmpty() || tz.length() > 63) {
    server.send(400, "text/plain; charset=utf-8", "参数无效");
    return;
  }

  preferences.putString("ssid", ssid);
  preferences.putString("pass", password);
  preferences.putString("tz", tz);
  server.send(200, "text/html; charset=utf-8",
              "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'><h2>设置已保存</h2><p>设备正在重启，并按网络开关恢复连接。</p>");
  rebootAt = millis() + 1200;
}

void handleNetworkSettings() {
  const String wifi = server.arg("wifi");
  const String hotspot = server.arg("hotspot");
  if ((wifi != "0" && wifi != "1") || (hotspot != "0" && hotspot != "1")) {
    server.send(400, "text/plain; charset=utf-8", "网络开关参数无效");
    return;
  }
  markUserActivity();
  server.send(200, "text/plain; charset=utf-8", "网络设置已保存");
  // Give the HTTP response time to leave before disabling its interface.
  queueClockNetworkSettings(wifi == "1", hotspot == "1", 250);
}

constexpr size_t MAX_PHOTO_NAME_BYTES = 128;
constexpr uint8_t PHOTO_THUMBNAIL_STEP = 6;
constexpr uint16_t PHOTO_THUMBNAIL_WIDTH = SCREEN_WIDTH / PHOTO_THUMBNAIL_STEP;
constexpr uint16_t PHOTO_THUMBNAIL_HEIGHT = SCREEN_HEIGHT / PHOTO_THUMBNAIL_STEP;
constexpr size_t PHOTO_THUMBNAIL_BYTES = PHOTO_THUMBNAIL_WIDTH * PHOTO_THUMBNAIL_HEIGHT * 2;

bool readPhotoName(String &name) {
  name = server.arg("name");
  name.trim();
  if (name.length() > MAX_PHOTO_NAME_BYTES) return false;
  for (size_t index = 0; index < name.length(); ++index) {
    const uint8_t byte = static_cast<uint8_t>(name[index]);
    if (byte < 0x20 || byte == 0x7f) return false;
  }
  return true;
}

void sendImageAlbum() {
  String json = F("{\"revision\":");
  json.reserve(170 + imageCount * 160);
  json += String(imageAlbumRevision);
  json += F(",\"photos\":[");
  bool first = true;
  for (uint8_t index = imageCount; index > 0; --index) {
    const uint8_t slot = imageAlbumOrder[index - 1];
    if (!isValidImageFile(IMAGE_SLOT_PATHS[slot])) continue;
    if (!first) json += ',';
    first = false;
    json += F("{\"slot\":");
    json += String(slot);
    json += F(",\"token\":");
    json += String(imageAlbumTokens[slot]);
    json += F(",\"name\":\"");
    json += jsonEscape(imageAlbumName(slot));
    json += F("\",\"current\":");
    json += slot == imageCurrentSlot ? F("true}") : F("false}");
  }
  json += F("]}");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json; charset=utf-8", json);
}

int8_t requestImageAlbumSlot() {
  const String value = server.arg("slot");
  if (value.isEmpty() || value.length() > 2) return -1;
  for (size_t index = 0; index < value.length(); ++index) {
    if (value[index] < '0' || value[index] > '9') return -1;
  }
  const long slot = value.toInt();
  if (slot >= IMAGE_SLOT_COUNT || !imageAlbumTokens[slot] ||
      !isValidImageFile(IMAGE_SLOT_PATHS[slot])) return -1;
  return static_cast<int8_t>(slot);
}

void sendImageAlbumPreview() {
  const int8_t slot = requestImageAlbumSlot();
  if (slot < 0 || server.arg("token") != String(imageAlbumTokens[slot])) {
    server.send(404, "text/plain; charset=utf-8", "照片已移动或删除");
    return;
  }
  File image = LittleFS.open(IMAGE_SLOT_PATHS[slot], FILE_READ);
  if (!image) {
    server.send(404, "text/plain; charset=utf-8", "照片无法读取");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  if (server.arg("size") != "thumb") {
    server.streamFile(image, "application/octet-stream");
    return;
  }

  uint8_t *thumbnail = static_cast<uint8_t *>(malloc(PHOTO_THUMBNAIL_BYTES));
  if (!thumbnail) {
    server.send(503, "text/plain; charset=utf-8", "设备内存不足");
    return;
  }
  bool complete = true;
  uint8_t row[SCREEN_WIDTH * 2];
  for (uint16_t y = 0; y < PHOTO_THUMBNAIL_HEIGHT; ++y) {
    const size_t offset = (y * PHOTO_THUMBNAIL_STEP + PHOTO_THUMBNAIL_STEP / 2) * sizeof(row);
    if (!image.seek(offset) || image.read(row, sizeof(row)) != sizeof(row)) {
      complete = false;
      break;
    }
    for (uint16_t x = 0; x < PHOTO_THUMBNAIL_WIDTH; ++x) {
      const size_t source = (x * PHOTO_THUMBNAIL_STEP + PHOTO_THUMBNAIL_STEP / 2) * 2;
      const size_t target = (y * PHOTO_THUMBNAIL_WIDTH + x) * 2;
      thumbnail[target] = row[source];
      thumbnail[target + 1] = row[source + 1];
    }
  }
  if (complete) {
    server.setContentLength(PHOTO_THUMBNAIL_BYTES);
    server.send(200, "application/octet-stream", "");
    server.sendContent(reinterpret_cast<const char *>(thumbnail), PHOTO_THUMBNAIL_BYTES);
  } else {
    server.send(500, "text/plain; charset=utf-8", "照片读取失败");
  }
  free(thumbnail);
}

void updateImageAlbum() {
  const int8_t slot = requestImageAlbumSlot();
  if (slot < 0 || server.arg("token") != String(imageAlbumTokens[slot])) {
    server.send(409, "text/plain; charset=utf-8", "照片已更新，请重试");
    return;
  }
  const String operation = server.arg("operation");
  markUserActivity();
  if (operation == "select") {
    setImageAlbumCurrent(slot);
    albumImageStepRequested = 0;
    nextAlbumAutoSwitchAt = 0;
    imageReloadRequested = true;
  } else if (operation == "rename") {
    String name;
    if (!readPhotoName(name) || name.isEmpty()) {
      server.send(400, "text/plain; charset=utf-8", "请输入 32 字以内的名称");
      return;
    }
    if (!setImageAlbumName(slot, name)) {
      server.send(500, "text/plain; charset=utf-8", "名称保存失败");
      return;
    }
  } else if (operation == "delete") {
    if (!deleteImageAlbumSlot(slot)) {
      server.send(500, "text/plain; charset=utf-8", "照片删除失败");
      return;
    }
  } else {
    server.send(400, "text/plain; charset=utf-8", "无效的照片操作");
    return;
  }
  sendImageAlbum();
}

void handleImageUpload() {
  if (!managementRequestAllowed(server)) return;
  HTTPUpload &upload = server.upload();
  if (upload.status == UPLOAD_FILE_START) {
    markUserActivity();
    uploadSucceeded = false;
    uploadError = String();
    uploadBytes = 0;
    LittleFS.remove(IMAGE_TEMP_PATH);
    String name;
    if (!readPhotoName(name)) {
      uploadError = "照片名称无效";
      return;
    }
    uploadFile = LittleFS.open(IMAGE_TEMP_PATH, FILE_WRITE);
    if (!uploadFile) uploadError = "无法创建临时文件";
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (uploadFile && uploadError.isEmpty()) {
      if (upload.currentSize > IMAGE_BYTES - uploadBytes) {
        uploadError = "图片尺寸不正确，必须为 480x480 RGB565";
        return;
      }
      const size_t written = uploadFile.write(upload.buf, upload.currentSize);
      uploadBytes += written;
      if (written != upload.currentSize) uploadError = "写入图片失败";
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (uploadFile) uploadFile.close();
    if (uploadError.isEmpty() && uploadBytes != IMAGE_BYTES) {
      uploadError = "图片尺寸不正确，必须为 480x480 RGB565";
    }
    if (uploadError.isEmpty()) {
      String name;
      uploadSucceeded = readPhotoName(name) && commitUploadedImageToHistory(name);
      if (uploadSucceeded) imageReloadRequested = true;
    }
    if (!uploadSucceeded) LittleFS.remove(IMAGE_TEMP_PATH);
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (uploadFile) uploadFile.close();
    LittleFS.remove(IMAGE_TEMP_PATH);
    uploadError = "上传已中止";
  }
}

void finishImageUpload() {
  if (uploadSucceeded) {
    server.send(200, "text/plain; charset=utf-8", "OK");
  } else {
    server.send(400, "text/plain; charset=utf-8", uploadError.isEmpty() ? "上传失败" : uploadError);
  }
}


constexpr size_t MAX_WALLPAPER_UPLOAD = 32UL * 1024 * 1024;
constexpr char WALLPAPER_TEMP_PATH[] = "/wallpaper/.upload.part";
File wallpaperUploadFile;
String wallpaperUploadPath;
String wallpaperUploadError;
size_t wallpaperUploadBytes = 0;
bool wallpaperUploadRotated = false;
bool tfUploadMusic = false;
bool tfUploadVideo = false;
bool tfUploadVideoAudio = false;
constexpr const char *MUSIC_TEMP_PATH = "/music/.upload.part";
const char *tfUploadTemp() { return tfUploadMusic ? MUSIC_TEMP_PATH : tfUploadVideo ? "/video/.upload.part" : WALLPAPER_TEMP_PATH; }
bool wallpaperUploadSucceeded = false;

void handleWallpaperUpload() {
  if (!managementRequestAllowed(server)) return;
  HTTPUpload &upload = server.upload();
  if (upload.status == UPLOAD_FILE_START) {
    wallpaperUploadFile.close();
    wallpaperUploadError = "";
    wallpaperUploadSucceeded = false;
    wallpaperUploadBytes = 0;
    wallpaperUploadRotated = server.arg("rotated") == "1";
    const String scene = server.arg("scene");
    const String name = upload.filename;
    String path = wallpaperUploadRotated ? "/wallpaper/rotated/" : "/wallpaper/";
    path += scene;
    path += '/';
    path += name;
    tfUploadMusic = server.uri() == "/music-upload";
    tfUploadVideo = server.uri() == "/video-upload";
    if (tfUploadMusic) path = "/music/" + name;
    if (tfUploadVideo) path = "/video/" + name;
    WeatherWallpaper::WeatherScene weatherScene;
    bool video = false;
    bool safeName = name.length() > 4 && name.length() <= 64;
    for (size_t i = 0; i < name.length() && safeName; ++i) {
      const char c = name[i];
      safeName = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    }
    constexpr const char *scenes[] = {
      "clear", "cloudy", "overcast", "rain", "thunder", "snow", "fog", "haze", "sand", "night"
    };
    bool validScene = false;
    for (const char *option : scenes) validScene |= scene == option;
    String extension = name;
    extension.toLowerCase();
    tfUploadVideoAudio = tfUploadVideo && extension.endsWith(".wav");
    const bool validType = tfUploadVideo ? (tfUploadVideoAudio || extension.endsWith(".mjpeg")) : tfUploadMusic ? (extension.endsWith(".mp3") || extension.endsWith(".wav") || extension.endsWith(".lrc")) :
      (validScene && WeatherWallpaper::assetTypeFromPath(path, weatherScene, video) && !video);
    if (!safeName || name[0] == '.' || !validType) {
      wallpaperUploadError = tfUploadVideo ? "请选择英文文件名的 MJPEG 或 WAV" : tfUploadMusic ? "请选择英文文件名的 MP3、WAV 或 LRC" : "请选择天气分类和英文文件名的 JWP 文件";
      return;
    }
    if (xiaozhiAudioOwned() || birthdayChimeActive || weatherPageVisible || (musicGenerator && musicGenerator->isRunning() && !musicPaused) || !WeatherWallpaper::readerIdle ||
        !WeatherWallpaper::decoderIdle || !WeatherWallpaper::displayIdle) {
      wallpaperUploadError = "请先停止媒体播放或结束语音对话";
      return;
    }
    if (!mountMusicSd()) {
      wallpaperUploadError = "无法读取 TF 卡";
      return;
    }
    markUserActivity();
    const String folder = path.substring(0, path.lastIndexOf('/'));
    if (!tfUploadMusic && !tfUploadVideo) {
      SD.mkdir("/wallpaper");
      if (wallpaperUploadRotated) SD.mkdir("/wallpaper/rotated");
    }
    if ((!SD.exists(folder.c_str()) && !SD.mkdir(folder.c_str())) ||
        SD.exists(path.c_str())) {
      wallpaperUploadError = "无法创建目录，或已存在同名文件";
      return;
    }
    wallpaperUploadPath = path;
    SD.remove(tfUploadTemp());
    wallpaperUploadFile = SD.open(tfUploadTemp(), FILE_WRITE);
    if (!wallpaperUploadFile) wallpaperUploadError = "无法创建 TF 卡临时文件";
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (!wallpaperUploadFile || !wallpaperUploadError.isEmpty()) return;
    if (upload.currentSize > MAX_WALLPAPER_UPLOAD - wallpaperUploadBytes ||
        wallpaperUploadFile.write(upload.buf, upload.currentSize) != upload.currentSize) {
      wallpaperUploadError = "文件超过 32 MiB，或 TF 卡写入失败";
      return;
    }
    wallpaperUploadBytes += upload.currentSize;
  } else if (upload.status == UPLOAD_FILE_END || upload.status == UPLOAD_FILE_ABORTED) {
    if (!wallpaperUploadFile) return;
    wallpaperUploadFile.close();
    if (upload.status == UPLOAD_FILE_ABORTED) wallpaperUploadError = "上传已中止";
    if (wallpaperUploadError.isEmpty()) {
      WeatherWallpaper::WallpaperHeader header{};
      File uploaded = SD.open(tfUploadTemp(), FILE_READ);
      bool valid = false;
      if (tfUploadMusic) {
        valid = uploaded && uploaded.size() > 0;
      } else if (tfUploadVideoAudio) {
        char wave[12]{};
        valid = uploaded && uploaded.read(reinterpret_cast<uint8_t *>(wave), sizeof(wave)) == sizeof(wave) &&
          memcmp(wave, "RIFF", 4) == 0 && memcmp(wave + 8, "WAVE", 4) == 0;
      } else {
        valid = uploaded && uploaded.size() > sizeof(header) &&
          uploaded.read(reinterpret_cast<uint8_t *>(&header), sizeof(header)) == sizeof(header) &&
          memcmp(header.magic, tfUploadVideo ? "MJP1" : "JWP1", 4) == 0 &&
          WeatherWallpaper::validHeader(header, !tfUploadVideo && wallpaperUploadRotated);
      }
      uploaded.close();
      if (!valid) wallpaperUploadError = tfUploadVideo ? "视频 MJP1 或 WAV 文件头不正确" : tfUploadMusic ? "文件为空" : "JWP 文件头或尺寸不正确";
      else if (!SD.rename(tfUploadTemp(), wallpaperUploadPath.c_str()))
        wallpaperUploadError = "无法保存至 TF 卡";
      else {
        wallpaperUploadSucceeded = true;
        if (tfUploadMusic) musicFilesChanged = true;
        else WeatherWallpaper::wallpaperFilesChanged = true;
      }
    }
    if (!wallpaperUploadSucceeded) SD.remove(tfUploadTemp());
  }
}

void finishWallpaperUpload() {
  server.send(wallpaperUploadSucceeded ? 200 : 400, "text/plain; charset=utf-8",
              wallpaperUploadSucceeded ? wallpaperUploadPath :
                (wallpaperUploadError.isEmpty() ? String("请先选择文件") : wallpaperUploadError));
}

void handleClearImage() {
  markUserActivity();
  if (clearImageHistory()) {
    server.send(200, "text/plain; charset=utf-8", "相册已清空");
  } else {
    server.send(500, "text/plain; charset=utf-8", "部分文件未能删除，请刷新相册后重试");
  }
}

void handleClockFont() {
  markUserActivity();
  const String value = server.arg("font");
  if (value.length() != 1 || value[0] < '0' || value[0] >= '0' + CLOCK_FONT_COUNT) {
    server.send(400, "text/plain; charset=utf-8", "字体参数无效");
    return;
  }

  pendingClockFontIndex = static_cast<uint8_t>(value[0] - '0');
  clockFontChangeRequested = true;
  server.send(200, "text/plain; charset=utf-8", "字体已保存");
}

void startWebServer() {
  if (webServerStarted) return;
  Serial.println("Starting web server...");
  ensureConfigPassphrase();
  if (!webRoutesConfigured) {
    server.addMiddleware([](WebServer &request, Middleware::Callback next) {
      if (managementRequestAllowed(request)) return next();
      request.requestAuthentication(DIGEST_AUTH, "AMOLED Clock");
      return false;
    });
    server.on("/", HTTP_GET, [] { server.send_P(200, "text/html; charset=utf-8", CLOCK_WEB_PAGE); });
    server.on("/status", HTTP_GET, handleStatus);
    server.on("/birthday-records", HTTP_GET, sendBirthdayRecords);
    server.on("/birthday-records", HTTP_POST, saveBirthdayRecord);
    server.on("/quote-settings", HTTP_GET, sendQuoteSettings);
    server.on("/quote-settings", HTTP_POST, saveQuoteSettings);
    server.on("/quote-refresh", HTTP_POST, refreshQuoteFromWeb);
    server.on("/xiaozhi-settings", HTTP_GET, sendXiaozhiSettings);
    server.on("/xiaozhi-settings", HTTP_POST, saveXiaozhiSettings);
    server.on("/save", HTTP_POST, handleSave);
    server.on("/network-settings", HTTP_POST, handleNetworkSettings);
    server.on("/wifi-scan", HTTP_POST, startNearbyWifiScan);
    server.on("/wifi-scan", HTTP_GET, sendNearbyWifiScan);
    server.on("/upload", HTTP_POST, finishImageUpload, handleImageUpload);
    server.on("/video-upload", HTTP_POST, finishWallpaperUpload, handleWallpaperUpload);
    server.on("/music-upload", HTTP_POST, finishWallpaperUpload, handleWallpaperUpload);
    server.on("/wallpaper-upload", HTTP_POST, finishWallpaperUpload, handleWallpaperUpload);
    server.on("/album", HTTP_GET, sendImageAlbum);
    server.on("/album", HTTP_POST, updateImageAlbum);
    server.on("/album-photo", HTTP_GET, sendImageAlbumPreview);
    server.on("/clear-image", HTTP_POST, handleClearImage);
    server.on("/font", HTTP_POST, handleClockFont);
    server.on("/sleep-settings", HTTP_POST, handleSleepSettings);
    server.on("/desktop-settings", HTTP_GET, sendDesktopSettings);
    server.on("/desktop-settings", HTTP_POST, saveDesktopSettings);
    server.on("/weather-settings", HTTP_POST, handleWeatherSettings);
    server.on("/background-switch", HTTP_POST, handleBackgroundSwitchSettings);
    server.on("/generate_204", HTTP_ANY, redirectToPortal);
    server.on("/hotspot-detect.html", HTTP_ANY, redirectToPortal);
    server.on("/fwlink", HTTP_ANY, redirectToPortal);
    server.onNotFound([] {
      if (managementRequestFromHotspot(server)) redirectToPortal();
      else server.send(404, "text/plain", "Not found");
    });
    webRoutesConfigured = true;
  }
  server.begin();
  webServerStarted = true;
  Serial.println("Web server ready");
}

void stopWebServer() {
  if (!webServerStarted) return;
  server.stop();
  webServerStarted = false;
}

void loadSettings() {
  preferences.begin("clock", false);
  loadPersonalSettings();
  loadDesktopSettings();
  loadXiaozhiSettings();
  savedSsid = preferences.getString("ssid", "");
  savedPassword = preferences.getString("pass", "");
  timezoneRule = preferences.getString("tz", "CST-8");
  weatherApiHost = preferences.getString("weather_host", CLOCK_QWEATHER_API_HOST);
  weatherApiKey = preferences.getString("weather_key", CLOCK_QWEATHER_API_KEY);
  weatherLocation = preferences.getString("weather_loc", CLOCK_QWEATHER_LOCATION);
  weatherAutoLocationEnabled = preferences.getBool("weather_geo", true);
  wifiUserEnabled = preferences.getBool("wifi_on", true);
  hotspotUserEnabled = preferences.getBool("ap_on", wifiUserEnabled && savedSsid.isEmpty());
  orientationLocked = preferences.getBool("orient_lock", false);
  // BLE is intentionally unavailable in this build. Clear the previous
  // preference so it cannot silently return after a future restart.
  if (preferences.getBool("bt_on", false)) preferences.putBool("bt_on", false);
  activeBrightness = max(
    preferences.getUChar("brightness", DEFAULT_ACTIVE_BRIGHTNESS),
    MIN_ACTIVE_BRIGHTNESS);
  nightStartMinute = min(preferences.getUShort(
    "night_start", DEFAULT_NIGHT_START_MINUTE), static_cast<uint16_t>(1439));
  nightEndMinute = min(preferences.getUShort(
    "night_end", DEFAULT_NIGHT_END_MINUTE), static_cast<uint16_t>(1439));
  if (nightStartMinute == nightEndMinute) {
    nightStartMinute = DEFAULT_NIGHT_START_MINUTE;
    nightEndMinute = DEFAULT_NIGHT_END_MINUTE;
  }
  idleSleepMinutes = constrain(preferences.getUShort(
    "idle_minutes", DEFAULT_IDLE_SLEEP_MINUTES),
    MIN_IDLE_SLEEP_MINUTES, MAX_IDLE_SLEEP_MINUTES);
  idleSleepEnabled = preferences.getBool("idle_on", true);
  sleepTimeDisplayEnabled = preferences.getBool("sleep_clock", false);
  albumAutoSwitchEnabled = preferences.getBool("album_auto", false);
  weatherAutoSwitchEnabled = preferences.getBool("weather_auto", true);
  weatherWallpaperFollowEnabled = preferences.getBool("weather_follow", true);
  albumSwitchMinutes = constrain(preferences.getUShort(
    "album_mins", DEFAULT_ALBUM_SWITCH_MINUTES),
    MIN_BACKGROUND_SWITCH_MINUTES, MAX_BACKGROUND_SWITCH_MINUTES);
  albumImageLimit = constrain(preferences.getUChar(
    "album_limit", DEFAULT_ALBUM_IMAGE_LIMIT), static_cast<uint8_t>(1),
    IMAGE_SLOT_COUNT);
  weatherSwitchMinutes = constrain(preferences.getUShort(
    "weather_mins", DEFAULT_WEATHER_SWITCH_MINUTES),
    MIN_BACKGROUND_SWITCH_MINUTES, MAX_BACKGROUND_SWITCH_MINUTES);
  audioVolume = constrain(preferences.getUChar("volume", DEFAULT_AUDIO_VOLUME), 0, 100);
  musicPlaybackMode = min<uint8_t>(
    preferences.getUChar("music_mode", MUSIC_MODE_REPEAT_ALL),
    MUSIC_MODE_COUNT - 1);
  for (uint8_t i = 0; i < 3; ++i) {
    char key[8];
    snprintf(key, sizeof(key), "a%u_h", i);
    alarmHours[i] = min<uint8_t>(preferences.getUChar(key, alarmHours[i]), 23);
    snprintf(key, sizeof(key), "a%u_m", i);
    alarmMinutes[i] = min<uint8_t>(preferences.getUChar(key, alarmMinutes[i]), 59);
    snprintf(key, sizeof(key), "a%u_on", i);
    alarmEnabled[i] = preferences.getBool(key, alarmEnabled[i]);
  }
  clockFontIndex = min(preferences.getUChar("clock_font", CLOCK_FONT_MONTSERRAT),
                       static_cast<uint8_t>(CLOCK_FONT_COUNT - 1));
  pendingClockFontIndex = clockFontIndex;
  applyClockFont();
  syncControlPanelSettings();
  syncAlarmUi();
  updateMusicPlaybackModeIcon();
}
