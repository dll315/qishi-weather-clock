// A dim desktop overlay is separate from the author's RTC-driven light sleep.
struct DialTheme {
  const char *name;
  uint32_t backdrop, ink, button;
};
constexpr std::array<DialTheme, 3> dialThemes = {{
  {"科技感", 0x07111E, 0xD8F8FF, 0x143B52},
  {"动漫感", 0x291E45, 0xF8EFFF, 0x674582},
  {"简约感", 0xE8E0D3, 0x382E27, 0xD5C8B5},
}};

struct DesktopSettings {
  uint8_t standbyMode = 0;  // 0 clock, 1 weather, 2 XiaoZhi
  uint8_t dialTheme = 0;
  uint16_t sleepAfter = 10;  // additional minutes in standby; zero keeps standby
  uint8_t batterySaver = 1;
  uint8_t standbyBrightness = DEFAULT_STANDBY_BRIGHTNESS_PERCENT;
  uint8_t appLimit = 3;
};
static_assert(offsetof(DesktopSettings, standbyBrightness) == 5,
              "Keep the legacy desktop settings prefix");

DesktopSettings desktopSettings;
bool batteryForcedSleep = false;
bool desktopSleepRequested = false;
uint32_t desktopStandbyAt = 0;
lv_obj_t *analogClockPage = nullptr;
lv_obj_t *analogDial = nullptr;
lv_obj_t *analogBackButton = nullptr;
lv_obj_t *analogThemeLabel = nullptr;
lv_obj_t *standbyPage = nullptr;
lv_obj_t *standbyDial = nullptr;
lv_obj_t *standbyTime = nullptr;
lv_obj_t *standbyTitle = nullptr;
lv_obj_t *standbyStatus = nullptr;
lv_obj_t *standbyAction = nullptr;
lv_obj_t *batteryPage = nullptr;
lv_obj_t *batteryLevel = nullptr;
lv_obj_t *batteryReading = nullptr;
lv_obj_t *batteryState = nullptr;
lv_obj_t *batteryMeter = nullptr;
int dialHour = 0, dialMinute = 0, dialSecond = 0;
bool dialTimeValid = false;
char dialDate[24] = {};

struct BatteryReading {
  bool ready = false, present = false, usb = false, charging = false;
  int percent = -1;
  uint16_t millivolts = 0;
};

BatteryReading batteryReadingCache;
uint8_t batteryLowSampleCount = 0;
constexpr uint8_t BATTERY_LOW_PERCENT = 15;
constexpr uint8_t BATTERY_CRITICAL_PERCENT = 5;

void drawDialBox(lv_draw_ctx_t *context, lv_point_t center, int halfWidth, int halfHeight,
                 lv_coord_t corner, uint32_t color, uint32_t border = 0, uint8_t width = 0,
                 uint32_t gradient = 0) {
  lv_draw_rect_dsc_t style;
  lv_draw_rect_dsc_init(&style);
  style.bg_color = lv_color_hex(color);
  style.radius = corner;
  style.border_width = width;
  style.border_color = lv_color_hex(border);
  if (gradient) {
    style.bg_grad.dir = LV_GRAD_DIR_VER;
    style.bg_grad.stops[0].color = style.bg_color;
    style.bg_grad.stops[1].color = lv_color_hex(gradient);
  }
  lv_area_t bounds;
  lv_area_set(&bounds, center.x - halfWidth, center.y - halfHeight,
              center.x + halfWidth, center.y + halfHeight);
  lv_draw_rect(context, &style, &bounds);
}

void drawDialDisc(lv_draw_ctx_t *context, lv_point_t center, int radius,
                  uint32_t color, uint32_t border = 0, uint8_t width = 0,
                  uint32_t gradient = 0) {
  drawDialBox(context, center, radius, radius, LV_RADIUS_CIRCLE, color, border, width, gradient);
}

lv_point_t dialOffset(lv_point_t center, int x, int y) {
  return {static_cast<lv_coord_t>(center.x + x), static_cast<lv_coord_t>(center.y + y)};
}

lv_point_t dialPoint(lv_point_t center, float turn, int radius) {
  const float radians = turn * 6.283185307f;
  return dialOffset(center, lroundf(sinf(radians) * radius), -lroundf(cosf(radians) * radius));
}

void drawDialLine(lv_draw_ctx_t *context, lv_point_t start, lv_point_t end,
                  uint32_t color, uint8_t width, bool rounded = true) {
  lv_draw_line_dsc_t style;
  lv_draw_line_dsc_init(&style);
  style.color = lv_color_hex(color);
  style.width = width;
  style.round_start = style.round_end = rounded;
  lv_draw_line(context, &style, &start, &end);
}

void drawDialArc(lv_draw_ctx_t *ctx, lv_point_t center, int radius,
                 uint16_t start, uint16_t end, uint32_t color, uint8_t width) {
  lv_draw_arc_dsc_t style;
  lv_draw_arc_dsc_init(&style);
  style.color = lv_color_hex(color);
  style.width = width;
  lv_draw_arc(ctx, &style, &center, radius, start, end);
}

void drawDialText(lv_draw_ctx_t *context, lv_point_t center, const char *text,
                  const lv_font_t *font, uint32_t color, lv_coord_t spacing = 0) {
  lv_draw_label_dsc_t style;
  lv_draw_label_dsc_init(&style);
  style.font = font;
  style.color = lv_color_hex(color);
  style.letter_space = spacing;
  style.align = LV_TEXT_ALIGN_CENTER;
  lv_area_t bounds;
  const int height = lv_font_get_line_height(font);
  lv_area_set(&bounds, center.x - 55, center.y - height / 2,
              center.x + 55, center.y - height / 2 + height - 1);
  lv_draw_label(context, &style, &bounds, text, nullptr);
}

struct DialHands {
  float hour, minute, second;
};

void drawTechHand(lv_draw_ctx_t *ctx, lv_point_t center, float turn, int length,
                  int halfWidth, uint32_t color) {
  const auto shoulder = dialPoint(center, turn, length - 17);
  const lv_point_t points[] = {
    dialPoint(center, turn, length), dialPoint(shoulder, turn + .25f, halfWidth),
    dialPoint(center, turn, -17), dialPoint(shoulder, turn - .25f, halfWidth),
  };
  lv_draw_rect_dsc_t style;
  lv_draw_rect_dsc_init(&style);
  style.bg_color = lv_color_hex(color);
  lv_draw_polygon(ctx, &style, points, 4);
}

void drawTechDial(lv_draw_ctx_t *ctx, lv_point_t center, int radius, bool compact,
                  const DialHands &hands) {
  constexpr uint32_t cyan = 0x5FE6F8;
  constexpr uint32_t white = 0xDDF8FF;
  drawDialDisc(ctx, center, radius, 0x101E31, 0x294059, 1);
  drawDialDisc(ctx, center, radius - 9, 0x142940, 0x294059, 1, 0x0A1526);
  for (int start = 5; start < 360; start += 90)
    drawDialArc(ctx, center, radius - 1, start, start + 79, start == 185 ? 0x247D9D : cyan, 2);
  for (int tick = 0; tick < 60; ++tick) {
    const float turn = tick / 60.0f;
    const bool cardinal = tick % 15 == 0;
    const bool hour = tick % 5 == 0;
    drawDialLine(ctx, dialPoint(center, turn, radius - 16),
                 dialPoint(center, turn, radius - (cardinal ? 30 : hour ? 27 : 22)),
                 cardinal ? cyan : hour ? 0x91C9DC : 0x527993, cardinal ? 3 : hour ? 2 : 1, false);
  }
  const char *numbers[] = {"12", "03", "06", "09"};
  for (int i = 0; i < 4; ++i)
    drawDialText(ctx, dialPoint(center, i / 4.0f, radius - 49), numbers[i],
                 compact ? &lv_font_montserrat_20 : &lv_font_montserrat_24, white, 2);

  if (!dialTimeValid) return;
  drawTechHand(ctx, center, hands.hour, radius * 47 / 100, 5, white);
  drawTechHand(ctx, center, hands.minute, radius - 66, 3, cyan);
  if (!compact)
    drawDialLine(ctx, dialPoint(center, hands.second, -32),
                 dialPoint(center, hands.second, radius - 31), 0xFFB66A, 1, false);
  drawDialDisc(ctx, center, 8, 0x112439, cyan, 1);
  drawDialDisc(ctx, center, 3, white);
}

void drawDialSparkle(lv_draw_ctx_t *ctx, lv_point_t center, int size, uint32_t color) {
  drawDialLine(ctx, dialOffset(center, 0, -size), dialOffset(center, 0, size), color, 2);
  drawDialLine(ctx, dialOffset(center, -size + 2, 0), dialOffset(center, size - 2, 0), color, 2);
}

void drawAnimeDial(lv_draw_ctx_t *ctx, lv_point_t center, int radius, bool compact,
                   const DialHands &hands) {
  constexpr uint32_t plum = 0x593567;
  drawDialDisc(ctx, center, radius, 0xB691DC, 0xEBD8F7, 2);
  drawDialDisc(ctx, center, radius - 7, 0xFFF6F0, 0xFFFFFF, 2, 0xE9D5F7);
  const char *numbers[] = {"12", "3", "6", "9"};
  for (int i = 0; i < 12; ++i) {
    const auto point = dialPoint(center, i / 12.0f, radius - 33);
    if (i % 3 == 0) {
      drawDialDisc(ctx, point, 19, 0xFFFAF5, 0xD9ACDE, 1);
      drawDialText(ctx, point, numbers[i / 3], &lv_font_montserrat_22, plum);
    } else {
      drawDialDisc(ctx, point, 4, i % 2 == 0 ? 0x966BC2 : 0xC977A5);
    }
  }

  const auto moon = dialOffset(center, -radius * 45 / 100, -radius * 39 / 100);
  drawDialDisc(ctx, moon, 17, 0xFBE8B6, 0xD9A976, 1);
  drawDialDisc(ctx, dialOffset(moon, -5, 4), 4, 0xEFCA98);
  drawDialDisc(ctx, dialOffset(moon, 6, -5), 3, 0xF0CD9D);
  drawDialSparkle(ctx, dialOffset(center, -radius * 66 / 100, -radius / 5), 5, 0xB178C0);
  drawDialSparkle(ctx, dialOffset(center, radius * 45 / 100, -radius * 43 / 100), 8, 0xB06FC5);
  drawDialSparkle(ctx, dialOffset(center, radius * 59 / 100, radius * 35 / 100), 6, 0xCF80AF);
  drawDialDisc(ctx, dialOffset(center, -radius * 51 / 100, radius * 43 / 100), 3, 0xAA7CC8);
  drawDialDisc(ctx, dialOffset(center, radius * 57 / 100, -radius * 32 / 100), 2, 0xC389CC);

  if (!dialTimeValid) return;
  const auto hourTip = dialPoint(center, hands.hour, radius * 46 / 100);
  const auto minuteTip = dialPoint(center, hands.minute, radius - 61);
  drawDialLine(ctx, center, hourTip, plum, 9);
  drawDialLine(ctx, center, hourTip, 0xD2A1EA, 5);
  drawDialLine(ctx, center, minuteTip, plum, 7);
  drawDialLine(ctx, center, minuteTip, 0xFFB0BC, 3);
  if (!compact) {
    const auto secondTip = dialPoint(center, hands.second, radius - 52);
    drawDialLine(ctx, dialPoint(center, hands.second, -24), secondTip, 0x9A4878, 2);
    drawDialDisc(ctx, secondTip, 3, 0x9A4878);
  }
  drawDialDisc(ctx, center, 8, 0xFFF1CE, plum, 1);
  drawDialSparkle(ctx, center, 4, 0xAE729F);
}

void drawMinimalDial(lv_draw_ctx_t *ctx, lv_point_t center, int radius, bool compact,
                     const DialHands &hands) {
  constexpr uint32_t ink = 0x302824;
  constexpr uint32_t accent = 0xA2533B;
  drawDialDisc(ctx, center, radius, 0xFFFAF1);
  for (int i = 0; i < 12; ++i) {
    const bool cardinal = i % 3 == 0;
    const float turn = i / 12.0f;
    drawDialLine(ctx, dialPoint(center, turn, radius - 16),
                 dialPoint(center, turn, radius - (cardinal ? 31 : 26)),
                 cardinal ? ink : 0x857569, cardinal ? 2 : 1, false);
  }
  const char *numbers[] = {"12", "3", "6", "9"};
  for (int i = 0; i < 4; ++i)
    drawDialText(ctx, dialPoint(center, i / 4.0f, radius - 49), numbers[i], &music_song_26, ink);
  if (!dialTimeValid) return;
  drawDialLine(ctx, dialPoint(center, hands.hour, -10),
               dialPoint(center, hands.hour, radius * 46 / 100), ink, 4);
  drawDialLine(ctx, dialPoint(center, hands.minute, -17),
               dialPoint(center, hands.minute, radius - 62), ink, 2);
  if (!compact)
    drawDialLine(ctx, dialPoint(center, hands.second, -28),
                 dialPoint(center, hands.second, radius - 29), accent, 1);
  drawDialDisc(ctx, center, 5, ink);
  drawDialDisc(ctx, center, 2, 0xFFFAF1);
}

lv_obj_t *sleepAnalogDial = nullptr;
uint8_t sleepDialTheme = 0;

void drawAnalogDial(lv_event_t *event) {
  const lv_obj_t *dial = lv_event_get_target(event);
  const bool compact = dial == standbyDial;
  const uint8_t theme = dial == sleepAnalogDial ? sleepDialTheme : desktopSettings.dialTheme;
  lv_area_t area;
  lv_obj_get_coords(dial, &area);
  const int half = (lv_area_get_width(&area) - 1) / 2;
  const lv_point_t center{static_cast<lv_coord_t>((area.x1 + area.x2) / 2),
                          static_cast<lv_coord_t>(area.y1 + half)};
  const int radius = half - 6;
  const DialHands hands{((dialHour % 12) + dialMinute / 60.0f) / 12.0f,
                        (dialMinute + (compact ? 0 : dialSecond) / 60.0f) / 60.0f,
                        dialSecond / 60.0f};
  auto *ctx = lv_event_get_draw_ctx(event);
  switch (theme) {
    case 0: drawTechDial(ctx, center, radius, compact, hands); break;
    case 1: drawAnimeDial(ctx, center, radius, compact, hands); break;
    case 2: drawMinimalDial(ctx, center, radius, compact, hands); break;
  }
  drawDialText(ctx, dialOffset(center, 0, radius + 22), dialTimeValid ? dialDate : "-- / --",
               &lv_font_montserrat_16, dialThemes[theme].ink, 1);
}

lv_obj_t *createDesktopSurface(lv_obj_t *screen, uint32_t color,
                               lv_event_cb_t gesture = nullptr) {
  lv_obj_t *page = lv_obj_create(screen);
  lv_obj_remove_style_all(page);
  lv_obj_set_size(page, SCREEN_WIDTH, SCREEN_HEIGHT);
  lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(page, lv_color_hex(color), 0);
  lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_flag(page, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
  if (gesture) lv_obj_add_event_cb(page, gesture, LV_EVENT_GESTURE, nullptr);
  return page;
}

lv_obj_t *createAnalogDial(lv_obj_t *parent, int y, int size) {
  auto *dial = lv_obj_create(parent);
  lv_obj_remove_style_all(dial);
  lv_obj_set_pos(dial, ((SCREEN_WIDTH - size) / 2) & ~1, y & ~1);
  lv_obj_set_size(dial, size, size + 28);
  lv_obj_clear_flag(dial, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(dial, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(dial, drawAnalogDial, LV_EVENT_DRAW_MAIN, nullptr);
  return dial;
}

bool refreshDialClock() {
  RTC_DateTime now;
  const bool previousTimeValid = dialTimeValid;
  dialTimeValid = rtcReady && rtcTimeValid && readRtcTime(now);
  bool compactDialChanged = dialTimeValid != previousTimeValid;
  if (dialTimeValid) {
    char date[sizeof(dialDate)];
    snprintf(date, sizeof(date), "%02u / %02u",
      static_cast<unsigned>(now.getMonth()), static_cast<unsigned>(now.getDay()));
    compactDialChanged = compactDialChanged || dialHour != now.getHour() ||
      dialMinute != now.getMinute() || strcmp(dialDate, date) != 0;
    dialHour = now.getHour();
    dialMinute = now.getMinute();
    dialSecond = now.getSecond();
    strlcpy(dialDate, date, sizeof(dialDate));
  }
  if (analogClockVisible && !desktopStandbyVisible) lv_obj_invalidate(analogDial);
  return compactDialChanged;
}

void applyDialTheme() {
  if (!analogClockPage) return;
  const auto &theme = dialThemes[desktopSettings.dialTheme];
  lv_obj_set_style_bg_color(analogClockPage, lv_color_hex(theme.backdrop), 0);
  for (auto *button : {analogBackButton, lv_obj_get_parent(analogThemeLabel)}) {
    lv_obj_set_style_bg_color(button, lv_color_hex(theme.button), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(button, 0), lv_color_hex(theme.ink), 0);
  }
  lv_label_set_text(analogThemeLabel, theme.name);
  if (analogClockVisible) lv_obj_invalidate(analogDial);
}

void stepAnalogTheme(int direction) {
  DesktopSettings changed = desktopSettings;
  changed.dialTheme = (changed.dialTheme + 3 + direction) % 3;
  if (preferences.putBytes("desktop_cfg", &changed, sizeof(changed)) != sizeof(changed))
    return;
  desktopSettings = changed;
  markUserActivity();
  applyDialTheme();
}

void showAnalogClock() {
  if (lowPowerMode || !analogClockPage) return;
  analogClockVisible = true;
  applyDialTheme();
  refreshDialClock();
  lv_obj_clear_flag(analogClockPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(analogClockPage);
  markUserActivity();
}

void hideAnalogClock(bool returnToMenu) {
  if (!analogClockVisible) return;
  analogClockVisible = false;
  lv_obj_add_flag(analogClockPage, LV_OBJ_FLAG_HIDDEN);
  if (returnToMenu && !lowPowerMode) showAppMenu(false);
}

const char *batteryStatusText() {
  if (!batteryReadingCache.ready) return "电源管理不可用";
  if (!batteryReadingCache.present) return batteryReadingCache.usb ? "USB 供电 · 未接电池" : "未接电池";
  if (batteryReadingCache.charging) return "正在充电";
  if (batteryReadingCache.usb) return "USB 供电";
  if (batteryReadingCache.percent >= 0 && batteryReadingCache.percent <= BATTERY_LOW_PERCENT)
    return "电量偏低";
  return "电池供电";
}

void updateBatteryPage() {
  if (!batteryPageVisible) return;
  if (batteryReadingCache.percent >= 0)
    lv_label_set_text_fmt(batteryLevel, "%d%%", batteryReadingCache.percent);
  else lv_label_set_text(batteryLevel, "--");
  if (batteryReadingCache.millivolts)
    lv_label_set_text_fmt(batteryReading, "%u mV", batteryReadingCache.millivolts);
  else lv_label_set_text(batteryReading, "-- mV");
  lv_label_set_text(batteryState, batteryStatusText());
  lv_bar_set_value(batteryMeter, max(batteryReadingCache.percent, 0), LV_ANIM_OFF);
  lv_obj_set_style_bg_color(batteryMeter,
    lv_color_hex(batteryReadingCache.percent >= 0 &&
      batteryReadingCache.percent <= BATTERY_LOW_PERCENT ? 0xDEA071 : 0x83D2B0),
    LV_PART_INDICATOR);
}

void sampleDesktopBattery() {
  batteryReadingCache = {};
  batteryReadingCache.ready = pmuReady;
  if (!pmuReady) {
    batteryLowSampleCount = 0;
    return;
  }
  batteryReadingCache.usb = power.isVbusIn();
  batteryReadingCache.present = power.isBatteryConnect();
  if (batteryReadingCache.present) {
    const uint16_t voltage = power.getBattVoltage();
    if (voltage >= 2500 && voltage <= 4600) {
      batteryReadingCache.millivolts = voltage;
      const int percent = power.getBatteryPercent();
      if (percent >= 0 && percent <= 100) batteryReadingCache.percent = percent;
    }
    batteryReadingCache.charging = batteryReadingCache.usb && power.isCharging();
  }
  if (!desktopSettings.batterySaver || batteryReadingCache.usb ||
      batteryReadingCache.percent < 0 || batteryReadingCache.percent > BATTERY_CRITICAL_PERCENT)
    batteryLowSampleCount = 0;
  else if (batteryLowSampleCount < 3) ++batteryLowSampleCount;
  updateBatteryPage();
}

void showBatteryPage() {
  if (!batteryPage || lowPowerMode) return;
  batteryPageVisible = true;
  updateBatteryPage();
  lv_obj_clear_flag(batteryPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(batteryPage);
}

void hideBatteryPage() {
  if (!batteryPageVisible) return;
  batteryPageVisible = false;
  lv_obj_add_flag(batteryPage, LV_OBJ_FLAG_HIDDEN);
  markUserActivity();
}

void updateStandbyLabel(lv_obj_t *label, const char *text) {
  if (strcmp(lv_label_get_text(label), text) != 0)
    lv_label_set_text(label, text);
}

void refreshStandbyContent(bool redrawDial) {
  const auto mode = desktopSettings.standbyMode;
  if (mode == 0) {
    updateStandbyLabel(standbyStatus, batteryStatusText());
    if (redrawDial) lv_obj_invalidate(standbyDial);
    return;
  }
  if (redrawDial) {
    char time[8] = "--:--";
    if (dialTimeValid) snprintf(time, sizeof(time), "%02d:%02d", dialHour, dialMinute);
    updateStandbyLabel(standbyTime, time);
  }
  if (mode == 1) {
    int16_t temperature;
    uint32_t updated;
    char condition[sizeof(WeatherWallpaper::currentConditionText)];
    portENTER_CRITICAL(&WeatherWallpaper::stateMux);
    temperature = WeatherWallpaper::temperatureC;
    updated = WeatherWallpaper::weatherLastSuccessAtMs;
    strlcpy(condition, WeatherWallpaper::currentConditionText, sizeof(condition));
    portEXIT_CRITICAL(&WeatherWallpaper::stateMux);
    char status[sizeof(condition) + 16];
    if (updated) {
      snprintf(status, sizeof(status), "%d°C  %s", temperature, condition);
      updateStandbyLabel(standbyStatus, status);
    } else {
      updateStandbyLabel(standbyStatus, "等待天气更新");
    }
  } else {
    updateStandbyLabel(standbyStatus, WiFi.status() == WL_CONNECTED ?
                      "轻触下方，进入对话" : "连接 Wi-Fi 后可对话");
  }
}

void updateStandbySurface() {
  if (!desktopStandbyVisible) return;
  const auto &theme = dialThemes[desktopSettings.dialTheme];
  const auto mode = desktopSettings.standbyMode;
  lv_obj_set_style_bg_color(standbyPage, lv_color_hex(mode == 0 ? theme.backdrop :
                         mode == 1 ? 0x13232E : 0x172541), 0);
  lv_obj_set_style_text_color(standbyTitle, lv_color_hex(mode == 0 ? theme.ink : 0xEDDCC2), 0);
  lv_obj_set_style_text_color(standbyStatus, lv_color_hex(mode == 0 ? theme.ink : 0xCDDCE7), 0);
  auto *actionLabel = lv_obj_get_child(standbyAction, 0);
  lv_obj_set_style_bg_color(standbyAction, lv_color_hex(mode == 0 ? theme.button : 0x365071), 0);
  lv_obj_set_style_text_color(actionLabel, lv_color_hex(mode == 0 ? theme.ink : 0xFFFFFF), 0);
  if (mode == 0) {
    lv_obj_clear_flag(standbyDial, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(standbyTime, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(standbyDial, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(standbyTime, LV_OBJ_FLAG_HIDDEN);
  }
  updateStandbyLabel(standbyTitle, mode == 0 ? theme.name : mode == 1 ? "天气" : "小智 AI");
  updateStandbyLabel(actionLabel, mode == 2 ? "打开小智" : "唤醒");
  refreshStandbyContent(true);
}

void enterDesktopStandby() {
  if (desktopStandbyVisible || lowPowerMode || !standbyPage) return;
  dismissSwitcherForSystem();
  desktopStandbyAt = millis();
  desktopStandbyVisible = true;
  refreshDialClock();
  updateStandbySurface();
  gfx->setBrightness(sleepBrightnessForCurrentTime());
  lv_obj_clear_flag(standbyPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(standbyPage);
}

void leaveDesktopStandby(bool openAssistant) {
  if (!desktopStandbyVisible) return;
  const bool open = openAssistant && desktopSettings.standbyMode == 2;
  desktopStandbyVisible = false;
  lv_obj_add_flag(standbyPage, LV_OBJ_FLAG_HIDDEN);
  gfx->setBrightness(activeBrightness);
  markUserActivity();
  if (open) {
    if (weatherPageVisible) hideWeatherWallpaperPage(false, false);
    if (appMenuVisible && wifiSetupPage && !lv_obj_has_flag(wifiSetupPage, LV_OBJ_FLAG_HIDDEN))
      closeWifiSetupPage();
    hideBatteryPage();
    hideControlPanel(false);
    hideAppMenu(false);
    hideAnalogClock(false);
    hideCalendarPage(false, false);
    hideAlarmPage(false, false);
    hideQuotePage(false);
    hideLevelPage(false);
    hideWoodenFishPage(false);
    hideBirthdayGiftPage(false);
    hideMusicPage(false, false);
    hideWeatherInfoPage(false, false);
    showXiaozhiPage();
  }
}

void createDesktopPages(lv_obj_t *screen) {
  analogClockPage = createDesktopSurface(screen, dialThemes[0].backdrop, appPageGestureEvent);
  analogDial = createAnalogDial(analogClockPage, 25, 360);
  analogBackButton = personalButton(analogClockPage, "返回", 29, 416, 115, dialThemes[0].button,
    [](lv_event_t *) { hideAnalogClock(true); });
  auto *theme = personalButton(analogClockPage, dialThemes[0].name, 334, 416, 116, dialThemes[0].button,
    [](lv_event_t *) { stepAnalogTheme(1); });
  analogThemeLabel = lv_obj_get_child(theme, 0);

  standbyPage = createDesktopSurface(screen, 0x13232E);
  standbyDial = createAnalogDial(standbyPage, 52, 304);
  standbyTitle = personalLabel(standbyPage, "", 36, 23, 408, 0xEDDCC2);
  standbyTime = personalLabel(standbyPage, "", 36, 125, 408, 0xE7F2FF, &lv_font_montserrat_48);
  standbyStatus = personalLabel(standbyPage, "", 36, 380, 408, 0xCDDCE7);
  for (auto *item : {standbyTitle, standbyTime, standbyStatus})
    lv_obj_set_style_text_align(item, LV_TEXT_ALIGN_CENTER, 0);
  standbyAction = personalButton(standbyPage, "唤醒", 163, 421, 154, 0x365071,
    [](lv_event_t *) { leaveDesktopStandby(true); });
  lv_obj_add_event_cb(standbyPage, [](lv_event_t *) { leaveDesktopStandby(false); },
                      LV_EVENT_CLICKED, nullptr);

  batteryPage = createDesktopSurface(screen, 0x172B2A);
  personalLabel(batteryPage, "电池管理", 36, 35, 410, 0xE5F5EF);
  batteryLevel = personalLabel(batteryPage, "--", 36, 106, 410, 0xE1F2E8,
                               &lv_font_montserrat_48);
  batteryMeter = lv_bar_create(batteryPage);
  lv_obj_set_pos(batteryMeter, 36, 192);
  lv_obj_set_size(batteryMeter, 408, 18);
  lv_bar_set_range(batteryMeter, 0, 100);
  batteryReading = personalLabel(batteryPage, "-- mV", 36, 249, 250, 0xCFDDD7);
  batteryState = personalLabel(batteryPage, "", 36, 304, 408, 0xD7D0BB);
  personalButton(batteryPage, "返回", 36, 410, 118, 0x36635A,
    [](lv_event_t *) { hideBatteryPage(); });
  personalButton(batteryPage, "待机", 168, 410, 118, 0x36635A,
    [](lv_event_t *) { hideBatteryPage(); enterDesktopStandby(); });
  personalButton(batteryPage, "睡眠", 300, 410, 144, 0x365071,
    [](lv_event_t *) { desktopSleepRequested = true; });
}

void serviceDesktop() {
  static uint32_t lastClock = 0;
  static uint32_t lastBattery = 0;
  const uint32_t now = millis();
  if (!lastBattery || now - lastBattery >= 5000) {
    lastBattery = now;
    sampleDesktopBattery();
  }
  if ((desktopStandbyVisible || analogClockVisible) && now - lastClock >= 1000) {
    lastClock = now;
    const bool dialChanged = refreshDialClock();
    if (desktopStandbyVisible) {
      if (dialChanged) gfx->setBrightness(sleepBrightnessForCurrentTime());
      refreshStandbyContent(dialChanged);
    }
  }
}

void loadDesktopSettings() {
  const size_t stored = preferences.getBytesLength("desktop_cfg");
  desktopSettings = {};
  if (stored == sizeof(desktopSettings)) {
    preferences.getBytes("desktop_cfg", &desktopSettings, sizeof(desktopSettings));
  } else if (stored == 6) {
    // Earlier firmware stored the same first five bytes with a trailing pad.
    uint8_t legacy[6];
    if (preferences.getBytes("desktop_cfg", legacy, sizeof(legacy)) == sizeof(legacy))
      memcpy(&desktopSettings, legacy, offsetof(DesktopSettings, standbyBrightness));
  }
  if (desktopSettings.standbyMode >= 3 || desktopSettings.dialTheme >= 3 ||
      desktopSettings.sleepAfter > 1440) desktopSettings = {};
  if (desktopSettings.standbyBrightness < MIN_STANDBY_BRIGHTNESS_PERCENT ||
      desktopSettings.standbyBrightness > 100)
    desktopSettings.standbyBrightness = DEFAULT_STANDBY_BRIGHTNESS_PERCENT;
  if (desktopSettings.appLimit < 1 || desktopSettings.appLimit > 3) desktopSettings.appLimit = 3;
  setSwitcherAppLimit(desktopSettings.appLimit);
  applyDialTheme();
}

void sendDesktopSettings() {
  String json = "{\"standby\":" + String(desktopSettings.standbyMode) +
    ",\"theme\":" + String(desktopSettings.dialTheme) +
    ",\"sleepAfter\":" + String(desktopSettings.sleepAfter) +
    ",\"brightness\":" + String(desktopSettings.standbyBrightness) +
    ",\"appLimit\":" + String(getSwitcherAppLimit()) +
    ",\"saver\":" + (desktopSettings.batterySaver ? "true" : "false") +
    ",\"percent\":" + String(batteryReadingCache.percent) +
    ",\"millivolts\":" + String(batteryReadingCache.millivolts) +
    ",\"usb\":" + (batteryReadingCache.usb ? "true" : "false") +
    ",\"charging\":" + (batteryReadingCache.charging ? "true" : "false") +
    ",\"status\":\"" + batteryStatusText() + "\"}";
  server.send(200, "application/json; charset=utf-8", json);
}

void saveDesktopSettings() {
  const auto number = [](const char *name) {
    const String value = server.arg(name);
    if (value.isEmpty() || value.length() > 4) return -1;
    return birthday::number(std::string_view(value.c_str(), value.length()));
  };
  const int standby = number("standby");
  const int theme = number("theme");
  const int sleepAfter = number("sleepAfter");
  const int brightness = server.hasArg("brightness") ?
    number("brightness") : desktopSettings.standbyBrightness;
  const int limit = server.hasArg("appLimit") ? number("appLimit") : desktopSettings.appLimit;
  if (standby < 0 || standby >= 3 || theme < 0 || theme >= 3 ||
      sleepAfter < 0 || sleepAfter > 1440 || brightness < MIN_STANDBY_BRIGHTNESS_PERCENT ||
      brightness > 100 || limit < 1 || limit > 3) {
    server.send(400, "text/plain; charset=utf-8", "待机亮度须为 10–100%，应用保留上限须为 1–3");
    return;
  }
  DesktopSettings changed;
  changed.standbyMode = standby;
  changed.dialTheme = theme;
  changed.sleepAfter = sleepAfter;
  changed.batterySaver = server.arg("saver") == "1";
  changed.standbyBrightness = brightness;
  changed.appLimit = limit;
  if (preferences.putBytes("desktop_cfg", &changed, sizeof(changed)) != sizeof(changed)) {
    server.send(500, "text/plain; charset=utf-8", "设置保存失败");
    return;
  }
  desktopSettings = changed;
  setSwitcherAppLimit(desktopSettings.appLimit);
  applyDialTheme();
  if (desktopStandbyVisible) {
    updateStandbySurface();
    gfx->setBrightness(sleepBrightnessForCurrentTime());
  }
  markUserActivity();
  sendDesktopSettings();
}
