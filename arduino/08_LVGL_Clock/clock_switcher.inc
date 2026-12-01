enum class SwitcherApp : uint8_t {
  Album, Analog, WeatherWallpaper, Weather, Video, Calendar, Alarm, Music,
  Quote, Xiaozhi, Settings, Level, WoodenFish, BirthdayGift, Count
};
enum class SwitcherAction : uint8_t { None, Open, Back, Resume, Close, Controls, Launcher };

constexpr size_t SWITCHER_APP_COUNT = static_cast<size_t>(SwitcherApp::Count);
constexpr SwitcherApp NO_SWITCHER_APP = SwitcherApp::Count;
constexpr const char *switcherNames[] = {
  "相册时钟", "指针时钟", "天气壁纸", "天气", "视频", "日历",
  "闹钟", "声屿", "每日一言", "小智 AI", "设置", "水平仪", "电子木鱼", "生日礼盒"
};
constexpr uint32_t switcherAccents[] = {
  0xAEC8F1, 0xE8C397, 0x93CEDA, 0x81C4CC, 0xAABAF4, 0xF2BABF,
  0xEEC2A9, 0xC5B8F3, 0xDCC7A1, 0x91D5EA, 0xC0CAD8, 0xA9DDC9, 0xF2BC8E, 0xF1B8CA
};
static_assert(std::size(switcherNames) == SWITCHER_APP_COUNT);
static_assert(std::size(switcherAccents) == SWITCHER_APP_COUNT);

struct SwitcherCard {
  lv_obj_t *row = nullptr;
  lv_obj_t *status = nullptr;
};

SwitcherCard switcherCards[SWITCHER_APP_COUNT];
std::array<uint32_t, SWITCHER_APP_COUNT> switcherRecency = {};
lv_obj_t *switcherPage = nullptr;
lv_obj_t *switcherList = nullptr;
lv_obj_t *switcherEmpty = nullptr;
lv_obj_t *switcherCapacity = nullptr;
SwitcherAction pendingSwitcherAction = SwitcherAction::None;
SwitcherApp pendingSwitcherApp = NO_SWITCHER_APP;
SwitcherApp previousSwitcherForeground = NO_SWITCHER_APP;
uint32_t switcherOrder = 0;
uint8_t switcherAppLimit = switcher_recency::maxApps;
bool switcherPausedWeather = false;
bool switcherPointerDown = false;
int16_t switcherPointerX = 0;
int16_t switcherPointerY = 0;
SwitcherAction switcherPointerAction = SwitcherAction::None;
SwitcherApp switcherPointerApp = NO_SWITCHER_APP;
lv_calendar_date_t switcherCalendarMonth = {};
birthday::Date switcherCalendarDate;

size_t switcherIndex(SwitcherApp app) { return static_cast<size_t>(app); }

bool switcherSettingsVisible() {
  return appMenuVisible && wifiSetupPage && !lv_obj_has_flag(wifiSetupPage, LV_OBJ_FLAG_HIDDEN);
}

bool switcherHasMusic() {
  return !videoAudioActive && musicGenerator && musicGenerator->isRunning();
}

SwitcherApp switcherForeground() {
  if (switcherSettingsVisible()) return SwitcherApp::Settings;
  if (appMenuVisible) return NO_SWITCHER_APP;
  if (analogClockVisible) return SwitcherApp::Analog;
  if (musicPageVisible) return SwitcherApp::Music;
  if (calendarPageVisible) return SwitcherApp::Calendar;
  if (quotePageVisible) return SwitcherApp::Quote;
  if (xiaozhiPageVisible) return SwitcherApp::Xiaozhi;
  if (levelPageVisible) return SwitcherApp::Level;
  if (woodenFishPageVisible) return SwitcherApp::WoodenFish;
  if (birthdayGiftPageVisible) return SwitcherApp::BirthdayGift;
  if (alarmPageVisible) return SwitcherApp::Alarm;
  if (weatherInfoPageVisible) return SwitcherApp::Weather;
  if (weatherPageVisible)
    return videoPlayerModeActive() ? SwitcherApp::Video : SwitcherApp::WeatherWallpaper;
  return SwitcherApp::Album;
}

void rememberSwitcherApp(SwitcherApp app) {
  if (app != NO_SWITCHER_APP) switcherRecency[switcherIndex(app)] = ++switcherOrder;
}

void forgetSwitcherApp(SwitcherApp app) {
  if (app != NO_SWITCHER_APP) switcherRecency[switcherIndex(app)] = 0;
  if (app == SwitcherApp::Calendar) {
    switcherCalendarMonth = {};
    switcherCalendarDate = {};
  }
}

void stopSwitcherSession(SwitcherApp app) {
  if (app == SwitcherApp::Music && switcherHasMusic()) stopMusicPlayback();
  if (app == SwitcherApp::Xiaozhi && (xiaozhiPageVisible || xiaozhiAudioOwned())) stopXiaozhiSession();
}

void observeSwitcherApps() {
  const auto app = switcherForeground();
  if (app != previousSwitcherForeground) {
    if (switcherHasMusic() && (app == SwitcherApp::Xiaozhi || app == SwitcherApp::Video ||
        app == SwitcherApp::WeatherWallpaper || app == SwitcherApp::WoodenFish ||
        app == SwitcherApp::BirthdayGift)) stopMusicPlayback();
    rememberSwitcherApp(app);
    previousSwitcherForeground = app;
  }
  if (app == SwitcherApp::Calendar && calendarWidget) {
    if (const auto *month = lv_calendar_get_showed_date(calendarWidget)) {
      switcherCalendarMonth = *month;
      switcherCalendarDate = birthdaySelectedDate;
    }
  }
  if (switcherHasMusic() && !switcherRecency[switcherIndex(SwitcherApp::Music)])
    rememberSwitcherApp(SwitcherApp::Music);
}

void renderSwitcherCards(bool reorder) {
  const auto foreground = switcherForeground();
  std::array<size_t, SWITCHER_APP_COUNT> active = {};
  size_t count = 0;
  for (size_t i = 0; i < SWITCHER_APP_COUNT; ++i) {
    auto &card = switcherCards[i];
    const bool hidden = lv_obj_has_flag(card.row, LV_OBJ_FLAG_HIDDEN);
    if (!switcherRecency[i]) {
      if (!hidden) lv_obj_add_flag(card.row, LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    const auto app = static_cast<SwitcherApp>(i);
    active[count++] = i;
    if (hidden) lv_obj_clear_flag(card.row, LV_OBJ_FLAG_HIDDEN);
    const char *status = app == foreground ? "当前应用" : "已挂起";
    if (app == SwitcherApp::Music && app != foreground && switcherHasMusic())
      status = musicPaused ? "已暂停" : "后台播放";
    if (strcmp(lv_label_get_text(card.status), status)) lv_label_set_text(card.status, status);
  }
  if (reorder) {
    std::sort(active.begin(), active.begin() + count, [](size_t left, size_t right) {
      return switcherRecency[left] > switcherRecency[right];
    });
    for (size_t i = 0; i < count; ++i) lv_obj_move_to_index(switcherCards[active[i]].row, i);
  }
  const bool emptyHidden = lv_obj_has_flag(switcherEmpty, LV_OBJ_FLAG_HIDDEN);
  if (count && !emptyHidden) lv_obj_add_flag(switcherEmpty, LV_OBJ_FLAG_HIDDEN);
  else if (!count && emptyHidden) lv_obj_clear_flag(switcherEmpty, LV_OBJ_FLAG_HIDDEN);
  char capacity[16];
  snprintf(capacity, sizeof(capacity), "%u", static_cast<unsigned>(count));
  if (strcmp(lv_label_get_text(switcherCapacity), capacity)) lv_label_set_text(switcherCapacity, capacity);
}

uint8_t getSwitcherAppLimit() { return switcherAppLimit; }

void setSwitcherAppLimit(uint8_t value) {
  switcherAppLimit = switcher_recency::limit(value);
  if (appSwitcherVisible) renderSwitcherCards(true);
}

void queueSwitcherAction(SwitcherAction action, SwitcherApp app = NO_SWITCHER_APP) {
  if (alarmAlertVisible || lowPowerMode || pendingSwitcherAction != SwitcherAction::None) return;
  pendingSwitcherAction = action;
  pendingSwitcherApp = app;
}

void requestSwitcherToggle() {
  queueSwitcherAction(appSwitcherVisible ? SwitcherAction::Back : SwitcherAction::Open);
}

void openSwitcher() {
  if (!switcherPage || appSwitcherVisible || lowPowerMode || desktopStandbyVisible) return;
  if (controlPanelVisible || controlPanelShowRequested || controlPanelHideRequested) return;
  observeSwitcherApps();
  appSwitcherVisible = true;
  switcherPausedWeather = weatherPageVisible;
  if (switcherPausedWeather) pauseWeatherWallpaperForControlPanel();
  renderSwitcherCards(true);
  lv_obj_scroll_to_y(switcherList, 0, LV_ANIM_OFF);
  lv_obj_clear_flag(switcherPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(switcherPage);
  markUserActivity();
}

bool dismissSwitcher(bool restoreMedia) {
  if (!appSwitcherVisible) return false;
  const bool resume = switcherPausedWeather && weatherPageVisible;
  switcherPausedWeather = false;
  appSwitcherVisible = false;
  lv_obj_add_flag(switcherPage, LV_OBJ_FLAG_HIDDEN);
  if (resume && restoreMedia) resumeWeatherWallpaperAfterControlPanel();
  return resume;
}

void dismissSwitcherForSystem() {
  pendingSwitcherAction = SwitcherAction::None;
  pendingSwitcherApp = NO_SWITCHER_APP;
  switcherPointerAction = SwitcherAction::None;
  switcherPointerDown = false;
  dismissSwitcher(false);
}

void hideSwitcherForeground(SwitcherApp app) {
  switch (app) {
    case SwitcherApp::Album: break;
    case SwitcherApp::Analog: hideAnalogClock(false); break;
    case SwitcherApp::WeatherWallpaper:
    case SwitcherApp::Video:
      if (app == SwitcherApp::Video) WeatherWallpaper::persistVideoPosition(true);
      hideWeatherWallpaperPage(false, false);
      switcherPausedWeather = false;
      break;
    case SwitcherApp::Weather: hideWeatherInfoPage(false, false); break;
    case SwitcherApp::Calendar: hideCalendarPage(false, false); break;
    case SwitcherApp::Alarm: hideAlarmPage(false, false); break;
    case SwitcherApp::Music:
      hideMusicPage(false, false);
      break;
    case SwitcherApp::Quote: hideQuotePage(false); break;
    case SwitcherApp::Xiaozhi: hideXiaozhiPage(false); break;
    case SwitcherApp::Level: hideLevelPage(false); break;
    case SwitcherApp::WoodenFish: hideWoodenFishPage(false); break;
    case SwitcherApp::BirthdayGift: hideBirthdayGiftPage(false); break;
    case SwitcherApp::Settings: closeWifiSetupPage(); break;
    case SwitcherApp::Count: break;
  }
}

void openSwitcherApp(SwitcherApp app) {
  if (app == NO_SWITCHER_APP) return;
  hideBatteryPage();
  const auto from = switcherForeground();
  if (app == from) {
    dismissSwitcher(true);
    return;
  }
  hideSwitcherForeground(from);
  dismissSwitcher(false);
  hideAppMenu(false);
  cancelPendingAppLaunches();
  switch (app) {
    case SwitcherApp::Album:
      lv_obj_invalidate(lv_scr_act());
      break;
    case SwitcherApp::Analog: showAnalogClock(); break;
    case SwitcherApp::WeatherWallpaper: showWeatherWallpaperPage(true); break;
    case SwitcherApp::Weather: showWeatherInfoPage(true); break;
    case SwitcherApp::Video: showVideoPlayerPage(true); break;
    case SwitcherApp::Calendar:
      showCalendarPage(false);
      if (switcherCalendarMonth.year && calendarWidget) {
        birthdaySelectedDate = switcherCalendarDate;
        lv_calendar_set_showed_date(calendarWidget, switcherCalendarMonth.year,
                                    switcherCalendarMonth.month);
        refreshBirthdayCalendar();
      }
      break;
    case SwitcherApp::Alarm: showAlarmPage(true); break;
    case SwitcherApp::Music: showMusicPage(true); break;
    case SwitcherApp::Quote: showQuotePage(); break;
    case SwitcherApp::Xiaozhi: showXiaozhiPage(); break;
    case SwitcherApp::Level: showLevelPage(); break;
    case SwitcherApp::WoodenFish: showWoodenFishPage(); break;
    case SwitcherApp::BirthdayGift: showBirthdayGiftPage(); break;
    case SwitcherApp::Settings:
      showAppMenu(false);
      openWifiSetupPage();
      break;
    case SwitcherApp::Count: break;
  }
}

void closeSwitcherApp(SwitcherApp app) {
  if (app == NO_SWITCHER_APP) return;
  stopSwitcherSession(app);
  if (app == switcherForeground()) {
    hideBatteryPage();
    hideSwitcherForeground(app);
    showAppMenu(false);
    lv_obj_move_foreground(switcherPage);
    previousSwitcherForeground = NO_SWITCHER_APP;
  }
  forgetSwitcherApp(app);
  renderSwitcherCards(true);
}

void processSwitcher() {
  if (lowPowerMode || alarmAlertVisible) {
    pendingSwitcherAction = SwitcherAction::None;
    return;
  }
  if (!appSwitcherVisible) observeSwitcherApps();
  if (screenFadeTransitionActive || desktopStandbyVisible) {
    pendingSwitcherAction = SwitcherAction::None;
    return;
  }
  const auto action = pendingSwitcherAction;
  const auto app = pendingSwitcherApp;
  pendingSwitcherAction = SwitcherAction::None;
  pendingSwitcherApp = NO_SWITCHER_APP;
  if (action == SwitcherAction::Open) { openSwitcher(); return; }
  if (!appSwitcherVisible) return;
  switch (action) {
    case SwitcherAction::Back: dismissSwitcher(true); break;
    case SwitcherAction::Resume: openSwitcherApp(app); break;
    case SwitcherAction::Close: closeSwitcherApp(app); break;
    case SwitcherAction::Controls:
      hideBatteryPage();
      dismissSwitcher(false);
      showControlPanel(true);
      break;
    case SwitcherAction::Launcher:
      hideBatteryPage();
      hideSwitcherForeground(switcherForeground());
      dismissSwitcher(false);
      showAppMenu(false);
      break;
    default: {
      static uint32_t lastRefresh = 0;
      if (millis() - lastRefresh >= 500) {
        lastRefresh = millis();
        renderSwitcherCards(false);
      }
    }
  }
}

SwitcherApp switcherCardAt(int16_t x, int16_t y) {
  lv_area_t view;
  lv_obj_get_coords(switcherList, &view);
  if (x < view.x1 || x > view.x2 || y < view.y1 || y > view.y2) return NO_SWITCHER_APP;
  for (size_t i = 0; i < SWITCHER_APP_COUNT; ++i) {
    const auto &card = switcherCards[i];
    if (!switcherRecency[i]) continue;
    lv_area_t bounds;
    lv_obj_get_coords(card.row, &bounds);
    if (x >= bounds.x1 && x <= bounds.x2 && y >= bounds.y1 && y <= bounds.y2)
      return static_cast<SwitcherApp>(i);
  }
  return NO_SWITCHER_APP;
}

// Runs on the LVGL input task before widget click delivery. A recognized
// gesture waits for finger-up so the card and the underlying app cannot click.
bool trackSwitcherTouch(bool pressed, int16_t x, int16_t y) {
  if (!pressed) {
    const bool consumed = switcherPointerDown && switcherPointerAction != SwitcherAction::None;
    if (consumed) queueSwitcherAction(switcherPointerAction, switcherPointerApp);
    switcherPointerDown = false;
    switcherPointerAction = SwitcherAction::None;
    return consumed;
  }
  if (!switcherPointerDown) {
    switcherPointerDown = true;
    switcherPointerX = x;
    switcherPointerY = y;
    switcherPointerApp = appSwitcherVisible ? switcherCardAt(x, y) : NO_SWITCHER_APP;
    switcherPointerAction = SwitcherAction::None;
    return false;
  }
  if (switcherPointerAction != SwitcherAction::None) return true;
  if (lowPowerMode || alarmAlertVisible || desktopStandbyVisible || controlPanelVisible ||
      controlPanelShowRequested || controlPanelHideRequested) return false;
  const int dx = x - switcherPointerX;
  const int dy = y - switcherPointerY;
  const auto gesture = switcher_input::classify(appSwitcherVisible,
    switcherPointerApp != NO_SWITCHER_APP, switcherPointerY, SWITCHER_TOP_EDGE, dx, dy);
  if (gesture == switcher_input::Gesture::Open) switcherPointerAction = SwitcherAction::Open;
  else if (gesture == switcher_input::Gesture::CloseCard) switcherPointerAction = SwitcherAction::Close;
  const bool cardDrag = appSwitcherVisible && switcherPointerApp != NO_SWITCHER_APP &&
    dx <= -20 && -dx * 2 >= abs(dy) * 3;
  if (switcherPointerAction == SwitcherAction::None && !cardDrag) return false;
  if (lv_indev_t *input = lv_indev_get_act()) lv_indev_wait_release(input);
  return true;
}

void cancelSwitcherTouch() {
  switcherPointerDown = false;
  switcherPointerAction = SwitcherAction::None;
}

void createSwitcher(lv_obj_t *screen) {
  switcherPage = createDesktopSurface(screen, 0x111B2B);
  lv_obj_set_style_bg_grad_color(switcherPage, lv_color_hex(0x172638), 0);
  lv_obj_set_style_bg_grad_dir(switcherPage, LV_GRAD_DIR_VER, 0);
  personalLabel(switcherPage, "应用切换", 28, 24, 270, 0xECF3FC);
  personalLabel(switcherPage, "点按切换  左滑关闭", 28, 65, 307, 0xB0C3D7);
  switcherCapacity = personalLabel(switcherPage, "", 349, 75, 96, 0xB0C3D7,
                                    &lv_font_montserrat_18);
  lv_obj_set_style_text_align(switcherCapacity, LV_TEXT_ALIGN_RIGHT, 0);
  personalButton(switcherPage, "返回", 338, 20, 109, 0x35516D,
    [](lv_event_t *) { queueSwitcherAction(SwitcherAction::Back); });

  switcherList = lv_obj_create(switcherPage);
  lv_obj_remove_style_all(switcherList);
  lv_obj_set_pos(switcherList, 25, 111);
  lv_obj_set_size(switcherList, 430, 282);
  lv_obj_set_flex_flow(switcherList, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(switcherList, 9, 0);
  lv_obj_set_scroll_dir(switcherList, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(switcherList, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_width(switcherList, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(switcherList, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(switcherList, lv_color_hex(0x8DA8C1), LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(switcherList, LV_OPA_70, LV_PART_SCROLLBAR);
  lv_obj_clear_flag(switcherList, LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_flag(switcherList, LV_OBJ_FLAG_SCROLLABLE);
  switcherEmpty = personalLabel(switcherPage, "当前没有应用", 35, 196, 410, 0xBACADD);
  lv_obj_set_style_text_align(switcherEmpty, LV_TEXT_ALIGN_CENTER, 0);
  for (size_t i = 0; i < SWITCHER_APP_COUNT; ++i) {
    auto &card = switcherCards[i];
    constexpr lv_coord_t rowWidth = 420;
    constexpr lv_coord_t rowHeight = 88;
    constexpr lv_coord_t closeWidth = 80;
    constexpr lv_coord_t closeMargin = 6;
    card.row = lv_obj_create(switcherList);
    lv_obj_remove_style_all(card.row);
    lv_obj_set_size(card.row, rowWidth, rowHeight);
    lv_obj_set_style_radius(card.row, 17, 0);
    lv_obj_set_style_pad_all(card.row, 0, 0);
    lv_obj_set_style_bg_color(card.row, lv_color_hex(0x24374B), 0);
    lv_obj_set_style_bg_opa(card.row, LV_OPA_COVER, 0);
    lv_obj_clear_flag(card.row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    auto *resume = lv_btn_create(card.row);
    lv_obj_remove_style_all(resume);
    lv_obj_set_size(resume, rowWidth - closeWidth - 2 * closeMargin, rowHeight);
    lv_obj_set_pos(resume, 0, 0);
    lv_obj_set_style_radius(resume, 17, 0);
    lv_obj_set_style_bg_color(resume, lv_color_hex(0x314962), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(resume, LV_OPA_COVER, LV_STATE_PRESSED);
    personalLabel(resume, switcherNames[i], 20, 8, 290, switcherAccents[i]);
    card.status = personalLabel(resume, "", 0, 0, 290, 0xC5D3E0);
    lv_obj_align(card.status, LV_ALIGN_BOTTOM_LEFT, 20, -8);
    lv_obj_add_event_cb(resume, [](lv_event_t *event) {
      queueSwitcherAction(SwitcherAction::Resume, static_cast<SwitcherApp>(
        reinterpret_cast<uintptr_t>(lv_event_get_user_data(event))));
    }, LV_EVENT_CLICKED, reinterpret_cast<void *>(i));
    auto *close = personalButton(card.row, "", 0, 0, closeWidth, 0x3D536A,
      [](lv_event_t *event) {
        queueSwitcherAction(SwitcherAction::Close, static_cast<SwitcherApp>(
          reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_target(event)))));
      });
    lv_obj_set_height(close, rowHeight - 2 * closeMargin);
    lv_obj_set_ext_click_area(close, closeMargin);
    auto *closeIcon = createTablerIcon(close, TABLER_ICON_X, 32, lv_color_hex(0xF2F7FE));
    lv_obj_center(closeIcon);
    lv_obj_align(close, LV_ALIGN_RIGHT_MID, -closeMargin, 0);
    lv_obj_set_user_data(close, reinterpret_cast<void *>(i));
  }
  personalButton(switcherPage, "应用列表", 25, 419, 202, 0x315976,
    [](lv_event_t *) { queueSwitcherAction(SwitcherAction::Launcher); });
  personalButton(switcherPage, "快捷控制", 253, 419, 202, 0x354C66,
    [](lv_event_t *) { queueSwitcherAction(SwitcherAction::Controls); });
}
