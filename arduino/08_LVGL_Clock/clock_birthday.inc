// Birthday Calendar uses the existing RTC and Gregorian LVGL calendar.
constexpr uint8_t BIRTHDAY_RECORD_LIMIT = 16;
constexpr int BIRTHDAY_NO_SELECTION = -1;

struct BirthdayRecord {
  int16_t year = 0;
  uint8_t month = 0, day = 0;
  birthday::Kind kind = birthday::Kind::Event;
  char title[55] = {};
  char message[121] = {};

  birthday::EntryDate date() const { return {kind, year, month, day}; }
};

struct BirthdayBook {
  uint8_t count = 0;
  BirthdayRecord records[BIRTHDAY_RECORD_LIMIT];
};

BirthdayBook birthdayBook;
uint32_t birthdayBookRevision = 0;
bool birthdaySoundEnabled = true;
int birthdayLastChimeDay = 0;
uint16_t birthdayReminderMinute = 9U * 60U;
int birthdayLastSeenDay = 0;
birthday::Date birthdaySelectedDate;
lv_calendar_date_t birthdayMarks[31];
lv_obj_t *birthdayDetails = nullptr;
lv_obj_t *calendarCountdown = nullptr;
lv_obj_t *calendarMonthLabel = nullptr;

void appPageGestureEvent(lv_event_t *event);

lv_obj_t *personalLabel(lv_obj_t *parent, const char *value, int16_t x,
                        int16_t y, int16_t width, uint32_t color,
                        const lv_font_t *font = &music_song_26) {
  lv_obj_t *label = lv_label_create(parent);
  lv_obj_set_pos(label, x, y);
  lv_obj_set_width(label, width);
  lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
  lv_label_set_text(label, value);
  lv_obj_add_flag(label, LV_OBJ_FLAG_GESTURE_BUBBLE);
  return label;
}

lv_obj_t *personalButton(lv_obj_t *parent, const char *value, int16_t x,
                         int16_t y, int16_t width, uint32_t color,
                         lv_event_cb_t callback) {
  lv_obj_t *button = lv_btn_create(parent);
  lv_obj_set_pos(button, x, y);
  lv_obj_set_size(button, width, 48);
  lv_obj_set_style_radius(button, 24, 0);
  lv_obj_set_style_pad_hor(button, 6, 0);
  lv_obj_set_style_pad_ver(button, 0, 0);
  lv_obj_set_style_shadow_width(button, 0, 0);
  lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
  lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(button, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_t *label = personalLabel(button, value, 0, 0, LV_SIZE_CONTENT, 0xFFFFFF);
  lv_obj_center(label);
  lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, nullptr);
  return button;
}

birthday::Date personalToday() {
  RTC_DateTime current;
  if (!rtcReady || !rtcTimeValid || !readRtcTime(current)) return {};
  return {current.getYear(), current.getMonth(), current.getDay()};
}

int birthdayRecordOn(birthday::Date date, bool birthdaysOnly = false) {
  const auto moon = birthday::lunar(date);
  for (uint8_t i = 0; i < birthdayBook.count; ++i) {
    const auto &record = birthdayBook.records[i];
    if ((!birthdaysOnly || record.kind != birthday::Kind::Event) &&
        birthday::occurs(record.date(), date, moon)) return i;
  }
  return BIRTHDAY_NO_SELECTION;
}

void showBirthdayDetails(birthday::Date date) {
  if (!birthdayDetails || !birthday::valid(date)) return;
  birthdaySelectedDate = date;
  char title[40];
  snprintf(title, sizeof(title), "%02d/%02d", date.month, date.day);
  String details(title);
  const auto moon = birthday::lunar(date);
  bool found = false;
  for (uint8_t i = 0; i < birthdayBook.count; ++i) {
    const auto &record = birthdayBook.records[i];
    if (!birthday::occurs(record.date(), date, moon)) continue;
    details += found ? "\n\n" : "  ·  ";
    found = true;
    if (record.kind != birthday::Kind::Event) details += "生日 · ";
    details += record.title;
    if (record.message[0]) {
      details += "\n";
      details += record.message;
    }
  }
  if (!found) details += "  ·  无记录";
  lv_label_set_text(birthdayDetails, details.c_str());
  lv_obj_scroll_to_y(lv_obj_get_parent(birthdayDetails), 0, LV_ANIM_OFF);
}

void updateCalendarCountdown() {
  if (!calendarCountdown) return;
  const auto today = personalToday();
  if (!birthday::valid(today)) {
    lv_label_set_text(calendarCountdown, "等待时间同步");
    return;
  }
  int next = -1;
  int days = -1;
  for (uint8_t i = 0; i < birthdayBook.count; ++i) {
    const int distance = birthday::daysUntil(birthdayBook.records[i].date(), today);
    if (distance >= 0 && (next < 0 || distance < days)) {
      next = i;
      days = distance;
    }
  }
  if (next < 0) {
    lv_label_set_text(calendarCountdown, "暂无即将到来的日程");
    return;
  }
  const auto &record = birthdayBook.records[next];
  const char *kind = record.kind == birthday::Kind::Event ? "事件" : "生日";
  if (days == 0) lv_label_set_text_fmt(calendarCountdown, "今天  ·  %s  %s", kind, record.title);
  else lv_label_set_text_fmt(calendarCountdown, "还有 %d 天  ·  %s  %s", days, kind, record.title);
}

void refreshBirthdayCalendar() {
  if (!calendarWidget) return;
  updateCalendarCountdown();
  const auto *visible = lv_calendar_get_showed_date(calendarWidget);
  if (!visible) return;
  const int year = visible->year, month = visible->month;
  if (calendarMonthLabel) lv_label_set_text_fmt(calendarMonthLabel, "%d 年 %d 月", year, month);
  uint8_t count = 0;
  for (int day = 1; day <= birthday::daysInMonth(year, month); ++day) {
    if (birthdayRecordOn({year, month, day}) == BIRTHDAY_NO_SELECTION) continue;
    birthdayMarks[count++] = {static_cast<uint16_t>(year),
                              static_cast<int8_t>(month), static_cast<int8_t>(day)};
  }
  lv_calendar_set_highlighted_dates(calendarWidget, birthdayMarks, count);
  if (birthdaySelectedDate.year == year && birthdaySelectedDate.month == month)
    showBirthdayDetails(birthdaySelectedDate);
  else
    showBirthdayDetails({year, month, 1});
}

void updateCalendarToday() {
  if (!calendarWidget) return;
  const auto today = personalToday();
  if (birthday::valid(today)) {
    birthdaySelectedDate = today;
    lv_calendar_set_today_date(calendarWidget, today.year, today.month, today.day);
    lv_calendar_set_showed_date(calendarWidget, today.year, today.month);
  }
  refreshBirthdayCalendar();
}

void birthdayCalendarEvent(lv_event_t *) {
  lv_calendar_date_t day;
  if (lv_calendar_get_pressed_date(calendarWidget, &day) == LV_RES_OK)
    showBirthdayDetails({day.year, day.month, day.day});
}
void birthdayTodayEvent(lv_event_t *) { updateCalendarToday(); }

void createCalendarPage(lv_obj_t *screen) {
  calendarPage = lv_obj_create(screen);
  lv_obj_remove_style_all(calendarPage);
  lv_obj_set_size(calendarPage, SCREEN_WIDTH, SCREEN_HEIGHT);
  lv_obj_set_style_bg_color(calendarPage, lv_color_hex(0xFAEFE5), 0);
  lv_obj_set_style_bg_opa(calendarPage, LV_OPA_COVER, 0);
  lv_obj_clear_flag(calendarPage, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_flag(calendarPage, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(calendarPage, appPageGestureEvent, LV_EVENT_GESTURE, nullptr);
  personalLabel(calendarPage, "日历", 30, 21, 250, 0x553A49);
  auto *today = personalButton(calendarPage, "今天", 336, 14, 112, 0xA55170, birthdayTodayEvent);
  lv_obj_remove_style_all(today);
  lv_obj_set_pos(today, 336, 14);
  lv_obj_set_size(today, 112, 48);
  lv_obj_set_style_radius(today, 20, 0);
  lv_obj_set_style_bg_color(today, lv_color_hex(0xA55170), 0);
  lv_obj_set_style_bg_opa(today, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(today, lv_color_hex(0x86405A), LV_STATE_PRESSED);

  calendarWidget = lv_calendar_create(calendarPage);
  lv_obj_set_pos(calendarWidget, 26, 72);
  lv_obj_set_size(calendarWidget, 428, 286);
  lv_obj_set_style_bg_color(calendarWidget, lv_color_hex(0xFFF9F3), 0);
  lv_obj_set_style_border_width(calendarWidget, 0, 0);
  lv_obj_set_style_outline_width(calendarWidget, 0, LV_STATE_FOCUS_KEY);
  lv_obj_set_scrollbar_mode(calendarWidget, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_style_pad_all(calendarWidget, 0, 0);
  lv_obj_set_style_pad_row(calendarWidget, 0, 0);
  lv_obj_set_style_radius(calendarWidget, 22, 0);
  lv_obj_set_style_text_font(calendarWidget, &music_song_26, 0);
  lv_obj_add_flag(calendarWidget, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_clear_flag(calendarWidget, LV_OBJ_FLAG_SCROLLABLE);
  static const char *week[] = {"日", "一", "二", "三", "四", "五", "六"};
  lv_calendar_set_day_names(calendarWidget, week);
  lv_obj_t *monthHeader = lv_calendar_header_arrow_create(calendarWidget);
  lv_obj_set_height(monthHeader, 44);
  lv_obj_set_style_pad_hor(monthHeader, 12, 0);
  lv_obj_set_style_pad_ver(monthHeader, 3, 0);
  lv_obj_clear_flag(monthHeader, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(monthHeader, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(monthHeader, [](lv_event_t *) {
    refreshBirthdayCalendar();
  }, LV_EVENT_CLICKED, nullptr);
  calendarMonthLabel = lv_obj_get_child(monthHeader, 1);
  lv_obj_set_style_text_font(calendarMonthLabel, &music_song_26, 0);
  lv_obj_set_style_text_color(calendarMonthLabel, lv_color_hex(0x553A49), 0);
  for (lv_obj_t *arrow : {lv_obj_get_child(monthHeader, 0), lv_obj_get_child(monthHeader, -1)}) {
    lv_obj_set_size(arrow, 40, 34);
    lv_obj_set_style_shadow_width(arrow, 0, 0);
    lv_obj_set_style_bg_color(arrow, lv_color_hex(0xF2DEE5), 0);
    lv_obj_set_style_bg_img_recolor(arrow, lv_color_hex(0x7A4158), 0);
    lv_obj_set_style_text_font(arrow, &lv_font_montserrat_22, 0);
    lv_obj_add_flag(arrow, LV_OBJ_FLAG_EVENT_BUBBLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  }
  lv_obj_t *dates = lv_calendar_get_btnmatrix(calendarWidget);
  lv_obj_add_flag(dates, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_set_style_pad_hor(dates, 10, 0);
  lv_obj_set_style_pad_ver(dates, 4, 0);
  lv_obj_set_style_pad_row(dates, 2, 0);
  lv_obj_set_style_pad_column(dates, 4, 0);
  lv_obj_set_style_border_width(dates, 0, LV_PART_ITEMS);
  lv_obj_set_style_border_width(dates, 0, LV_PART_MAIN);
  lv_obj_set_style_outline_width(dates, 0, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_shadow_width(dates, 0, LV_PART_MAIN);
  lv_obj_set_scrollbar_mode(dates, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_style_radius(dates, 8, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(dates, LV_OPA_TRANSP, LV_PART_ITEMS);
  lv_obj_add_event_cb(dates, [](lv_event_t *event) {
    auto *draw = lv_event_get_draw_part_dsc(event);
    if (!draw || draw->part != LV_PART_ITEMS || !draw->rect_dsc) return;
    auto *matrix = lv_event_get_target(event);
    // The calendar adds its own border to today after applying widget styles.
    const bool today = lv_btnmatrix_has_btn_ctrl(matrix, draw->id, LV_BTNMATRIX_CTRL_CUSTOM_1);
    const bool marked = lv_btnmatrix_has_btn_ctrl(matrix, draw->id, LV_BTNMATRIX_CTRL_CUSTOM_2);
    if (!today && !marked) return;
    draw->rect_dsc->border_width = 0;
    draw->rect_dsc->bg_opa = LV_OPA_COVER;
    draw->rect_dsc->bg_color = lv_color_hex(today ? 0xA55170 : 0xF2DEE5);
    if (today && draw->label_dsc) draw->label_dsc->color = lv_color_white();
  }, LV_EVENT_DRAW_PART_BEGIN, nullptr);
  lv_obj_set_style_text_font(dates, &music_song_26, LV_PART_ITEMS);
  lv_obj_set_style_text_color(dates, lv_color_hex(0x553A49), LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(dates, LV_OPA_COVER, LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(dates, lv_color_hex(0xF2DEE5), LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_add_event_cb(calendarWidget, birthdayCalendarEvent, LV_EVENT_VALUE_CHANGED, nullptr);

  lv_obj_t *detailsView = lv_obj_create(calendarPage);
  lv_obj_remove_style_all(detailsView);
  lv_obj_set_pos(detailsView, 26, 367);
  lv_obj_set_size(detailsView, 428, 67);
  lv_obj_set_style_pad_hor(detailsView, 8, 0);
  lv_obj_set_style_pad_ver(detailsView, 2, 0);
  lv_obj_clear_flag(detailsView, LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_set_scroll_dir(detailsView, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(detailsView, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_width(detailsView, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(detailsView, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(detailsView, lv_color_hex(0xBD899B), LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(detailsView, LV_OPA_COVER, LV_PART_SCROLLBAR);
  birthdayDetails = personalLabel(detailsView, "", 0, 0, lv_pct(100), 0x553A49);
  calendarCountdown = personalLabel(calendarPage, "", 32, 440, 416, 0x805168);
  lv_obj_set_height(calendarCountdown, 32);
  lv_label_set_long_mode(calendarCountdown, LV_LABEL_LONG_DOT);

  lv_obj_add_flag(calendarPage, LV_OBJ_FLAG_HIDDEN);
  updateCalendarToday();
}

bool birthdayRemindersEnabled() {
  if (!birthdaySoundEnabled) return false;
  for (uint8_t i = 0; i < birthdayBook.count; ++i)
    if (birthdayBook.records[i].kind != birthday::Kind::Event) return true;
  return false;
}

bool birthdayReminderDue(RTC_DateTime &current) {
  if (!birthdaySoundEnabled || current.getHour() * 60U + current.getMinute() <
      birthdayReminderMinute) return false;
  const birthday::Date today{current.getYear(), current.getMonth(), current.getDay()};
  return birthday::shouldChime(today, true, birthdayRecordOn(today, true) !=
                               BIRTHDAY_NO_SELECTION, birthdayLastChimeDay);
}

void serviceBirthdayCalendar() {
  static uint32_t lastCheck = 0;
  if (millis() - lastCheck < 1000) return;
  lastCheck = millis();
  RTC_DateTime current;
  if (!rtcReady || !rtcTimeValid || !readRtcTime(current)) return;
  const birthday::Date today{current.getYear(), current.getMonth(), current.getDay()};
  if (!birthday::valid(today)) return;
  const int day = birthday::dateCode(today);
  if (birthdayLastSeenDay != day) {
    birthdayLastSeenDay = day;
    if (calendarPageVisible) updateCalendarToday();
  }
  if (birthdayReminderDue(current) && startBirthdayChime()) {
    birthdayLastChimeDay = day;
    preferences.putInt("birthday_day", day);
  }
}

void loadBirthdaySettings() {
  if (preferences.getBytesLength("birthday_book") == sizeof(birthdayBook)) {
    preferences.getBytes("birthday_book", &birthdayBook, sizeof(birthdayBook));
    if (birthdayBook.count > BIRTHDAY_RECORD_LIMIT) birthdayBook = {};
  }
  if (!birthdayBookRevision) birthdayBookRevision = esp_random() | 1U;
  const uint16_t reminder = preferences.getUShort("birth_alarm", 0xffffU);
  if (reminder == 0xffffU) {
    birthdaySoundEnabled = preferences.getBool("birthday_audio", true);
    birthdayReminderMinute = min<uint16_t>(1439, preferences.getUShort("birth_rem_min", 540));
  } else {
    birthdaySoundEnabled = (reminder & 0x8000U) != 0;
    birthdayReminderMinute = min<uint16_t>(1439, reminder & 0x7fffU);
  }
  birthdayLastChimeDay = preferences.getInt("birthday_day", 0);
  refreshBirthdayCalendar();
}

void sendBirthdayRecords() {
  String json = String("{\"chime\":") + (birthdaySoundEnabled ? "true" : "false") +
    ",\"reminderMinute\":" + String(birthdayReminderMinute) +
    ",\"revision\":" + String(birthdayBookRevision) + ",\"records\":[";
  for (uint8_t i = 0; i < birthdayBook.count; ++i) {
    const auto &record = birthdayBook.records[i];
    if (i) json += ',';
    char date[72];
    snprintf(date, sizeof(date),
      "{\"kind\":%u,\"year\":%d,\"month\":%u,\"day\":%u,\"title\":\"",
      static_cast<unsigned>(record.kind), record.year, record.month, record.day);
    json += date;
    json += jsonEscape(record.title);
    json += "\",\"message\":\"";
    json += jsonEscape(record.message);
    json += "\"}";
  }
  json += "]}";
  server.send(200, "application/json; charset=utf-8", json);
}

void saveBirthdayRecord() {
  const String operation = server.arg("operation");
  if (operation == "sound") {
    const bool enabled = server.arg("enabled") == "1";
    uint16_t minute = birthdayReminderMinute;
    if (server.hasArg("time") && !parseClockMinute(server.arg("time"), minute)) {
      server.send(400, "text/plain; charset=utf-8", "请检查生日提醒时刻");
      return;
    }
    const uint16_t setting = minute | (enabled ? 0x8000U : 0);
    if (preferences.putUShort("birth_alarm", setting) == sizeof(setting)) {
      birthdayReminderMinute = minute;
      birthdaySoundEnabled = enabled;
      if (!enabled) stopBirthdayChime();
      sendBirthdayRecords();
    } else {
      server.send(500, "text/plain; charset=utf-8", "提示音设置保存失败");
    }
    return;
  }
  if (server.hasArg("index") && server.arg("revision") != String(birthdayBookRevision)) {
    server.send(409, "text/plain; charset=utf-8", "记录已被其他操作修改，请重新选择");
    return;
  }
  auto number = [](const char *name) {
    const String value = server.arg(name);
    if (value.isEmpty() || value.length() > 4) return -1;
    return birthday::number(std::string_view(value.c_str(), value.length()));
  };
  const int index = number("index");
  BirthdayBook change = birthdayBook;
  if (operation == "delete" && index >= 0 && index < change.count) {
    for (int i = index; i + 1 < change.count; ++i) change.records[i] = change.records[i + 1];
    change.records[--change.count] = {};
  } else if (operation == "save") {
    const int kind = number("kind"), year = number("year");
    const int month = number("month"), day = number("day");
    const int slot = server.hasArg("index") ? index : change.count;
    String title = server.arg("title");
    const String message = server.arg("message");
    title.trim();
    if (kind < 0 || kind > 3 || slot < 0 ||
        (server.hasArg("index") && slot >= change.count) ||
        slot >= BIRTHDAY_RECORD_LIMIT || title.isEmpty() ||
        title.length() >= sizeof(BirthdayRecord::title) ||
        message.length() >= sizeof(BirthdayRecord::message) ||
        !birthday::validEntryDate({static_cast<birthday::Kind>(kind), year, month, day})) {
      server.send(400, "text/plain; charset=utf-8", "请检查日期、标题和备注，最多保存 16 条");
      return;
    }
    auto &record = change.records[slot];
    record = {};
    record.kind = static_cast<birthday::Kind>(kind);
    record.year = kind == 0 ? year : 0;
    record.month = month;
    record.day = day;
    title.toCharArray(record.title, sizeof(record.title));
    message.toCharArray(record.message, sizeof(record.message));
    if (slot == change.count) ++change.count;
  } else {
    server.send(400, "text/plain; charset=utf-8", "记录已更改，请重新载入");
    return;
  }
  if (preferences.putBytes("birthday_book", &change, sizeof(change)) != sizeof(change)) {
    server.send(500, "text/plain; charset=utf-8", "保存失败");
    return;
  }
  birthdayBook = change;
  if (!++birthdayBookRevision) ++birthdayBookRevision;
  refreshBirthdayCalendar();
  sendBirthdayRecords();
}
