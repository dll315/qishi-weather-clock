// Full-screen app menu opened by swiping upward from the clock's bottom edge.
// App icons are native-size LVGL Alpha-8 assets generated from Tabler's
// official 24x24, 2 px round-stroke outline artwork.
// Sources: https://tabler.io/icons/icon/clock
//          https://tabler.io/icons/icon/calendar
//          https://tabler.io/icons/icon/alarm
//          https://tabler.io/icons/icon/adjustments
//          https://tabler.io/icons/icon/music
// Included once by 08_LVGL_Clock.ino inside its private namespace.

constexpr int16_t APP_MENU_SIZE = 480;
constexpr int16_t APP_MENU_TILE_SIZE = 176;
constexpr int16_t APP_MENU_TILE_LEFT = 52;
constexpr int16_t APP_MENU_TILE_TOP = 52;
constexpr int16_t APP_MENU_TILE_GAP_X = 24;
constexpr int16_t APP_MENU_TILE_GAP_Y = 24;
constexpr uint8_t APP_MENU_ITEMS_PER_PAGE = 4;
lv_obj_t *clockModeSelector = nullptr;
bool clockModeChoiceBusy = false;
uint32_t clockModeChoiceSuppressedUntil = 0;

enum AppMenuItem : uint8_t {
  APP_MENU_CLOCK = 0,
  APP_MENU_ALARM,
  APP_MENU_SETTINGS,
  APP_MENU_MUSIC,
  APP_MENU_CALENDAR,
  APP_MENU_VIDEO,
  APP_MENU_WEATHER,
  APP_MENU_QUOTE,
  APP_MENU_XIAOZHI,
  APP_MENU_LEVEL,
  APP_MENU_WOODEN_FISH,
  APP_MENU_BIRTHDAY_GIFT
};

void cancelPendingAppLaunches() {
  // A touch sample must never leave two page constructors armed. Hide requests
  // are not touched here because they belong to an already-visible app.
  calendarPageShowRequested = false;
  alarmPageShowRequested = false;
  musicPageShowRequested = false;
  weatherPageShowRequested = false;
  weatherInfoPageShowRequested = false;
  appMenuHideRequested = false;
}

void consumeCurrentTouchRelease() {
  lv_indev_t *input = lv_indev_get_act();
  if (input) lv_indev_wait_release(input);
}

void updateAppMenuPageVisibility() {
  for (uint8_t i = 0; i < APP_MENU_PAGE_COUNT; ++i) {
    if (appMenuPages[i]) {
      if (i == appMenuPageIndex) lv_obj_clear_flag(appMenuPages[i], LV_OBJ_FLAG_HIDDEN);
      else lv_obj_add_flag(appMenuPages[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (appMenuPageDots[i]) {
      lv_obj_set_size(appMenuPageDots[i], i == appMenuPageIndex ? 9 : 6,
                      i == appMenuPageIndex ? 9 : 6);
      lv_obj_set_style_bg_opa(appMenuPageDots[i],
                              i == appMenuPageIndex ? LV_OPA_COVER : LV_OPA_30, 0);
      lv_obj_align(appMenuPageDots[i], LV_ALIGN_BOTTOM_MID, (static_cast<int>(i) - 1) * 18, -13);
    }
  }
}

void showAppMenu(bool fade) {
  if (!appMenu || lowPowerMode || appMenuVisible || appMenuShowRequested ||
      controlPanelVisible || controlPanelShowRequested || calendarPageVisible ||
      calendarPageShowRequested || alarmPageVisible || alarmPageShowRequested ||
      musicPageVisible || musicPageShowRequested || weatherPageVisible ||
      weatherPageShowRequested || weatherInfoPageVisible ||
      weatherInfoPageShowRequested || quotePageVisible || xiaozhiPageVisible ||
      levelPageVisible || woodenFishPageVisible || birthdayGiftPageVisible ||
      analogClockVisible || desktopStandbyVisible || batteryPageVisible) return;
  if (fade) {
    appMenuHideRequested = false;
    appMenuShowRequested = true;
    return;
  }

  appMenuVisible = true;
  lv_obj_clear_flag(appMenu, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(appMenu);
}

void hideAppMenu(bool fade) {
  if (!appMenu) return;
  if (!appMenuVisible && lv_obj_has_flag(appMenu, LV_OBJ_FLAG_HIDDEN) &&
      !appMenuShowRequested && !appMenuHideRequested) return;
  if (fade) {
    appMenuShowRequested = false;
    appMenuHideRequested = true;
    return;
  }

  appMenuVisible = false;
  appMenuHideRequested = false;
  appMenuShowRequested = false;
  if (clockModeSelector) lv_obj_add_flag(clockModeSelector, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(appMenu, LV_OBJ_FLAG_HIDDEN);
}

void showCalendarPage(bool fade) {
  if (!calendarPage || lowPowerMode || calendarPageVisible ||
      calendarPageShowRequested) return;
  if (fade) {
    calendarPageHideRequested = false;
    calendarPageShowRequested = true;
    return;
  }

  updateCalendarToday();
  calendarPageVisible = true;
  lv_obj_clear_flag(calendarPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(calendarPage);
}

void hideCalendarPage(bool fade, bool returnToMenu) {
  if (!calendarPage) return;
  if (!calendarPageVisible && lv_obj_has_flag(calendarPage, LV_OBJ_FLAG_HIDDEN) &&
      !calendarPageShowRequested && !calendarPageHideRequested) return;
  if (fade) {
    calendarPageShowRequested = false;
    calendarPageHideRequested = true;
    return;
  }

  calendarPageVisible = false;
  calendarPageHideRequested = false;
  calendarPageShowRequested = false;
  lv_obj_add_flag(calendarPage, LV_OBJ_FLAG_HIDDEN);
  if (returnToMenu && !lowPowerMode) showAppMenu(false);
}

void requestCalendarMonthStep(int8_t direction) {
  if (!calendarPageVisible || !calendarWidget || !direction || lowPowerMode) return;
  calendarMonthStepRequested = direction > 0 ? 1 : -1;
}

void processCalendarPageActions() {
  if (!calendarMonthStepRequested || !calendarPageVisible || !calendarWidget ||
      lowPowerMode) return;
  const int8_t direction = calendarMonthStepRequested;
  calendarMonthStepRequested = 0;
  const lv_calendar_date_t *shown = lv_calendar_get_showed_date(calendarWidget);
  if (!shown) return;
  int32_t year = static_cast<int32_t>(shown->year);
  int32_t month = static_cast<int32_t>(shown->month) + direction;
  if (month > 12) {
    month = 1;
    ++year;
  } else if (month < 1) {
    month = 12;
    --year;
  }
  if (year < birthday::MinYear || year > birthday::MaxYear) return;
  const bool rotated = displayRotation == LV_DISP_ROT_90 ||
                       displayRotation == LV_DISP_ROT_270;
  if (rotated) beginScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
  lv_calendar_set_showed_date(calendarWidget, static_cast<uint32_t>(year),
                              static_cast<uint32_t>(month));
  refreshBirthdayCalendar();
  lv_obj_invalidate(calendarPage);
  if (rotated) {
    lv_refr_now(nullptr);
    endScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
  }
}

void handleGlobalNavigationStep(int8_t direction) {
  if (alarmAlertVisible) return;
  if (lowPowerWeatherStandby) {
    if (direction && acceptStandbyNavigationKey()) enterLowPowerClockMode(direction < 0);
    return;
  }
  if (appSwitcherVisible) { if (direction < 0) requestSwitcherToggle(); return; }
  if (direction && desktopStandbyVisible) {
    if (direction > 0) {
      if (acceptStandbyNavigationKey()) startWeatherStandbyFromDesktop();
    }
    else leaveDesktopStandby(false);
    return;
  }
  if (batteryPageVisible) return;
  if (!direction || lowPowerMode || controlPanelVisible || controlPanelShowRequested ||
      appMenuVisible || appMenuShowRequested) return;
  markUserActivity();
  if (analogClockVisible) {
    stepAnalogTheme(direction);
  } else if (woodenFishPageVisible) {
    if (direction > 0) toggleWoodenFishMute();
    else hideWoodenFishPage(true);
  } else if (levelPageVisible) {
    if (direction < 0) hideLevelPage(true);
  } else if (birthdayGiftPageVisible) {
    if (direction < 0) hideBirthdayGiftPage(true);
  } else if (calendarPageVisible) {
    requestCalendarMonthStep(direction);
  } else if (quotePageVisible) {
    stepDailyQuote(direction);
  } else if (xiaozhiPageVisible) {
    if (direction < 0) hideXiaozhiPage(true);
    else xiaozhiTalkKey();
  } else if (alarmPageVisible) {
    selectAlarmSlotRelative(direction);
  } else if (musicPageVisible) {
    selectAdjacentMusicTrack(direction);
  } else if (weatherPageVisible) {
    // Physical +/- and weather swipes share the same ordered scene playlist.
    selectAdjacentWeatherWallpaper(direction);
  } else if (weatherInfoPageVisible) {
    return;
  } else {
    selectAdjacentImage(direction);
  }
}

void processWeatherTouchGesture() {
  const lv_dir_t direction =
    static_cast<lv_dir_t>(weatherTouchGestureDirection);
  if (direction == LV_DIR_NONE) return;
  const int16_t startY = weatherTouchGestureStartY;
  weatherTouchGestureDirection = LV_DIR_NONE;
  weatherTouchGestureStartY = -1;

  static uint32_t suppressedUntil = 0;
  const uint32_t now = millis();
  if ((!weatherPageVisible && !weatherInfoPageVisible) || lowPowerMode || appSwitcherVisible ||
      controlPanelVisible ||
      controlPanelShowRequested || screenFadeTransitionActive ||
      orientationTransitionBlanked ||
      (weatherPageVisible && videoPlayerSeekGestureSuppressed()) ||
      static_cast<int32_t>(now - suppressedUntil) < 0) return;
  suppressedUntil = now + 300;
  markUserActivity();

  if (weatherInfoPageVisible) {
    if ((direction == LV_DIR_LEFT || direction == LV_DIR_RIGHT) &&
        handleWeatherInfoHorizontalGesture(direction)) return;
    if (direction == LV_DIR_TOP) hideWeatherInfoPage(true, true);
    else if (direction == LV_DIR_BOTTOM) showControlPanel(true);
    return;
  }

  if (direction == LV_DIR_LEFT) {
    handleGlobalNavigationStep(1);
  } else if (direction == LV_DIR_RIGHT) {
    handleGlobalNavigationStep(-1);
  } else if (direction == LV_DIR_BOTTOM && startY >= 0 &&
             startY <= CONTROL_PANEL_GESTURE_EDGE) {
    showControlPanel(true);
  } else if (direction == LV_DIR_TOP && startY >=
             SCREEN_HEIGHT - CONTROL_PANEL_GESTURE_EDGE) {
    hideWeatherWallpaperPage(true, true);
  } else if (direction == LV_DIR_BOTTOM) {
    handleGlobalNavigationStep(-1);
  } else if (direction == LV_DIR_TOP) {
    handleGlobalNavigationStep(1);
  }
}

void processAppMenuTransition() {
  if (lowPowerMode || screenFadeTransitionActive) return;
  if (appMenuPageStepRequested && appMenuVisible) {
    const int8_t step = appMenuPageStepRequested;
    appMenuPageStepRequested = 0;
    const uint8_t nextPage = constrain(
      static_cast<int16_t>(appMenuPageIndex) + step, 0, APP_MENU_PAGE_COUNT - 1);
    if (nextPage != appMenuPageIndex) {
      beginScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
      appMenuPageIndex = nextPage;
      updateAppMenuPageVisibility();
      lv_obj_invalidate(appMenu);
      lv_refr_now(nullptr);
      endScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
    }
  } else if (appMenuShowRequested) {
    appMenuShowRequested = false;
    beginScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
    showAppMenu(false);
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(nullptr);
    endScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
  } else if (appMenuHideRequested) {
    appMenuHideRequested = false;
    beginScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
    hideAppMenu(false);
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(nullptr);
    endScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
  } else if (calendarPageShowRequested) {
    calendarPageShowRequested = false;
    beginScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
    hideAppMenu(false);
    showCalendarPage(false);
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(nullptr);
    endScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
  } else if (calendarPageHideRequested) {
    calendarPageHideRequested = false;
    beginScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
    hideCalendarPage(false, true);
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(nullptr);
    endScreenFade(activeBrightness, QUICK_SCREEN_FADE_FRAME_MS);
  }
}

void openWifiSetupPage();
void closeWifiSetupPage();

void appMenuItemEvent(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED) return;
  // LVGL can emit CLICKED for the tile that originally received a horizontal
  // swipe. The menu gesture handler arms this short release guard so paging
  // and launching an app remain two distinct actions.
  const uint32_t now = millis();
  if (!appMenuVisible || !touchIsTap() || appSwitcherVisible || controlPanelVisible || controlPanelShowRequested ||
      (clockModeSelector &&
       !lv_obj_has_flag(clockModeSelector, LV_OBJ_FLAG_HIDDEN)) ||
      static_cast<int32_t>(now - appMenuClickSuppressedUntil) < 0) return;
  const AppMenuItem item = static_cast<AppMenuItem>(
    reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  if (item > APP_MENU_BIRTHDAY_GIFT) return;
  // Guard every normal click too, not only a preceding swipe. CST9217 can
  // occasionally report another press after release, especially near a
  // rotation; without this lock the second sample could launch another tile.
  appMenuClickSuppressedUntil = now + 450;
  consumeCurrentTouchRelease();
  cancelPendingAppLaunches();
  if (item == APP_MENU_CLOCK) {
    if (clockModeSelector) {
      clockModeChoiceBusy = false;
      // Do not let the release which opened the modal immediately select the
      // mode button under the same physical finger position.
      clockModeChoiceSuppressedUntil = now + 250;
      lv_obj_clear_flag(clockModeSelector, LV_OBJ_FLAG_HIDDEN);
      lv_obj_move_foreground(clockModeSelector);
    }
  } else if (item == APP_MENU_CALENDAR) {
    showCalendarPage(true);
  } else if (item == APP_MENU_VIDEO) {
    showVideoPlayerPage(true);
  } else if (item == APP_MENU_WEATHER) {
    showWeatherInfoPage(true);
  } else if (item == APP_MENU_QUOTE) {
    hideAppMenu(false);
    showQuotePage();
  } else if (item == APP_MENU_XIAOZHI) {
    hideAppMenu(false);
    showXiaozhiPage();
  } else if (item == APP_MENU_LEVEL) {
    hideAppMenu(false);
    showLevelPage();
  } else if (item == APP_MENU_WOODEN_FISH) {
    hideAppMenu(false);
    showWoodenFishPage();
  } else if (item == APP_MENU_BIRTHDAY_GIFT) {
    hideAppMenu(false);
    showBirthdayGiftPage();
  } else if (item == APP_MENU_ALARM) {
    showAlarmPage(true);
  } else if (item == APP_MENU_MUSIC) {
    showMusicPage(true);
  } else {
    openWifiSetupPage();
  }
}

void openWifiSetupPage() {
  if (!wifiSetupPage) return;
  updateWifiSetupPage();
  lv_obj_clear_flag(wifiSetupPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(wifiSetupPage);
}

void closeWifiSetupPage() {
  if (!wifiSetupPage) return;
  lv_obj_add_flag(wifiSetupPage, LV_OBJ_FLAG_HIDDEN);
}

void wifiSetupBackEvent(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !wifiSetupPage) return;
  markUserActivity();
  consumeCurrentTouchRelease();
  appMenuClickSuppressedUntil = millis() + 300;
  closeWifiSetupPage();
}

lv_obj_t *wifiSetupToggleLabels[2] = {};
lv_obj_t *wifiSetupApAddress = nullptr;
lv_obj_t *wifiSetupLanAddress = nullptr;
lv_obj_t *wifiSetupLanPassword = nullptr;

void updateWifiSetupPage() {
  if (!wifiSetupLanPassword) return;
  const bool connected = wifiUserEnabled && WiFi.status() == WL_CONNECTED;
  lv_label_set_text(wifiSetupToggleLabels[0], wifiUserEnabled ? "Wi-Fi ON" : "Wi-Fi OFF");
  lv_label_set_text(wifiSetupToggleLabels[1], hotspotUserEnabled ? "Hotspot ON" : "Hotspot OFF");
  for (uint8_t i = 0; i < 2; ++i)
    lv_obj_set_style_bg_color(lv_obj_get_parent(wifiSetupToggleLabels[i]),
      lv_color_hex((i == 0 ? wifiUserEnabled : hotspotUserEnabled) ? 0x2463BB : 0x20242D), 0);
  lv_label_set_text(wifiSetupSsidLabel, portalActive ? apSsid :
    (hotspotUserEnabled ? "Hotspot unavailable" : "Turn on hotspot to connect"));
  if (portalActive) {
    lv_label_set_text_fmt(wifiSetupApAddress, "http://%s  |  %u clients",
                          WiFi.softAPIP().toString().c_str(),
                          static_cast<unsigned>(WiFi.softAPgetStationNum()));
  } else {
    lv_label_set_text(wifiSetupApAddress, "");
  }
  if (connected) {
    lv_label_set_text_fmt(wifiSetupLanAddress, "LAN  http://%s",
                          WiFi.localIP().toString().c_str());
    lv_label_set_text_fmt(wifiSetupLanPassword, "Login  clock / %s", configPassphrase);
  } else {
    lv_label_set_text(wifiSetupLanAddress, wifiConnectionPending ?
      "Connecting to Wi-Fi..." : (wifiUserEnabled ? "Wi-Fi disconnected" : "Wi-Fi is off"));
    lv_label_set_text(wifiSetupLanPassword, "");
  }
}

lv_obj_t *createWifiSetupLabel(int16_t y, const lv_font_t *font, lv_color_t color) {
  lv_obj_t *label = lv_label_create(wifiSetupPage);
  lv_obj_set_width(label, 430);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, color, 0);
  lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
  return label;
}

void createWifiSetupPage() {
  wifiSetupPage = lv_obj_create(appMenu);
  lv_obj_remove_style_all(wifiSetupPage);
  lv_obj_set_pos(wifiSetupPage, 0, 0);
  lv_obj_set_size(wifiSetupPage, APP_MENU_SIZE, APP_MENU_SIZE);
  lv_obj_set_style_bg_color(wifiSetupPage, lv_color_hex(0x0D0F14), 0);
  lv_obj_set_style_bg_opa(wifiSetupPage, LV_OPA_COVER, 0);
  lv_obj_clear_flag(wifiSetupPage,
                    LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_flag(wifiSetupPage, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t *backButton = lv_btn_create(wifiSetupPage);
  lv_obj_set_size(backButton, 56, 56);
  lv_obj_align(backButton, LV_ALIGN_TOP_LEFT, 22, 22);
  lv_obj_set_style_radius(backButton, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(backButton, lv_color_hex(0x20242D), 0);
  lv_obj_set_style_bg_opa(backButton, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(backButton, 1, 0);
  lv_obj_set_style_border_color(backButton, lv_color_hex(0x3D4654), 0);
  lv_obj_set_style_shadow_width(backButton, 0, 0);
  lv_obj_clear_flag(backButton,
                    LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(backButton, wifiSetupBackEvent, LV_EVENT_CLICKED, nullptr);
  createTablerIcon(backButton, TABLER_ICON_CHEVRON_LEFT, 30);

  lv_obj_t *title = lv_label_create(wifiSetupPage);
  lv_label_set_text(title, "Network");
  lv_obj_set_style_text_font(title, &lv_font_montserrat_30, 0);
  lv_obj_set_style_text_color(title, lv_color_white(), 0);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 33);

  for (uint8_t i = 0; i < 2; ++i) {
    lv_obj_t *button = lv_btn_create(wifiSetupPage);
    lv_obj_set_size(button, 192, 60);
    lv_obj_align(button, LV_ALIGN_TOP_MID, i == 0 ? -105 : 105, 97);
    lv_obj_set_style_radius(button, 14, 0);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(button, [](lv_event_t *event) {
      markUserActivity();
      toggleClockNetworkInterface(lv_event_get_user_data(event) != nullptr);
    }, LV_EVENT_CLICKED, i == 0 ? nullptr : wifiSetupPage);
    wifiSetupToggleLabels[i] = lv_label_create(button);
    lv_obj_set_style_text_font(wifiSetupToggleLabels[i], &lv_font_montserrat_22, 0);
    lv_obj_center(wifiSetupToggleLabels[i]);
  }

  wifiSetupSsidLabel = createWifiSetupLabel(191, &lv_font_montserrat_22,
                                           lv_color_hex(UI_ACCENT_BLUE));
  wifiSetupApAddress = createWifiSetupLabel(233, &lv_font_montserrat_18,
                                            lv_color_hex(0xCBD5E1));
  wifiSetupLanAddress = createWifiSetupLabel(308, &lv_font_montserrat_22,
                                             lv_color_hex(UI_ACCENT_MINT));
  wifiSetupLanPassword = createWifiSetupLabel(352, &lv_font_montserrat_18,
                                              lv_color_hex(0xCBD5E1));

  updateWifiSetupPage();
  lv_obj_add_flag(wifiSetupPage, LV_OBJ_FLAG_HIDDEN);
}

bool appExitSwipeRequested = false;

void processAppExitSwipe() {
  if (!appExitSwipeRequested) return;
  appExitSwipeRequested = false;
  if (lowPowerMode || appSwitcherVisible || controlPanelVisible) return;
  if (musicPlaylistVisible) hideMusicPlaylist();
  else if (alarmPageVisible) hideAlarmPage(false, true);
  else if (calendarPageVisible) hideCalendarPage(true, true);
  else if (musicPageVisible) hideMusicPage(true, true);
  else if (quotePageVisible) hideQuotePage(true);
  else if (xiaozhiPageVisible) hideXiaozhiPage(true);
  else if (levelPageVisible) hideLevelPage(true);
  else if (woodenFishPageVisible) hideWoodenFishPage(true);
  else if (birthdayGiftPageVisible) hideBirthdayGiftPage(true);
  else if (analogClockVisible) hideAnalogClock(true);
}

// Shared by full-screen apps. Both weather screens finalize gestures from the
// physical touch release so their child objects cannot swallow vertical swipes.
void appPageGestureEvent(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_GESTURE || lowPowerMode || appSwitcherVisible) return;
  lv_indev_t *input = lv_indev_get_act();
  if (!input || controlPanelVisible || controlPanelShowRequested) return;
  markUserActivity();
  lv_dir_t direction = logicalGestureDirection(input);
  if (direction == LV_DIR_BOTTOM && gestureStartY >= 0 && gestureStartY <= SWITCHER_TOP_EDGE) return;
  if (weatherPageVisible || weatherInfoPageVisible) {
    // This object callback is intentionally inert so child labels, direct-LCD
    // video and LVGL gesture bubbling cannot duplicate the physical gesture.
    return;
  }
  if (musicPlaylistVisible) {
    gestureStartX = -1;
    gestureStartY = -1;
    if (direction == LV_DIR_TOP) {
      lv_indev_wait_release(input);
      appExitSwipeRequested = true;
    }
    return;
  }
  if ((xiaozhiPageVisible || levelPageVisible || woodenFishPageVisible || birthdayGiftPageVisible) &&
      (direction == LV_DIR_LEFT || direction == LV_DIR_RIGHT)) return;
  if (direction == LV_DIR_LEFT) {
    gestureStartX = -1;
    gestureStartY = -1;
    handleGlobalNavigationStep(1);
  } else if (direction == LV_DIR_RIGHT) {
    gestureStartX = -1;
    gestureStartY = -1;
    handleGlobalNavigationStep(-1);
  } else if (!alarmPageVisible && direction == LV_DIR_BOTTOM &&
             gestureStartY >= 0 &&
             gestureStartY <= CONTROL_PANEL_GESTURE_EDGE) {
    gestureStartX = -1;
    gestureStartY = -1;
    showControlPanel(true);
  } else if (direction == LV_DIR_TOP) {
    lv_indev_wait_release(input);
    gestureStartX = -1;
    gestureStartY = -1;
    appExitSwipeRequested = true;
  }
}

void clockModeChoiceEvent(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !touchIsTap()) return;
  const uint32_t now = millis();
  if (!clockModeSelector ||
      lv_obj_has_flag(clockModeSelector, LV_OBJ_FLAG_HIDDEN) ||
      clockModeChoiceBusy ||
      static_cast<int32_t>(now - clockModeChoiceSuppressedUntil) < 0) return;
  const uintptr_t choice = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
  if (choice > 3) return;
  clockModeChoiceBusy = true;
  // Suppress both another modal callback and a click-through into the app menu
  // after the modal becomes hidden. Only the next explicit opening unlocks it.
  appMenuClickSuppressedUntil = now + 500;
  consumeCurrentTouchRelease();
  cancelPendingAppLaunches();
  lv_obj_add_flag(clockModeSelector, LV_OBJ_FLAG_HIDDEN);
  markUserActivity();
  if (choice == 0) hideAppMenu(true);
  else if (choice == 1) showWeatherWallpaperPage(true);
  else if (choice == 2) { hideAppMenu(false); showAnalogClock(); }
}

lv_obj_t *createClockModeButton(lv_obj_t *parent, int16_t x,
                                const lv_img_dsc_t *icon,
                                uint32_t color, uintptr_t choice) {
  lv_obj_t *button = lv_btn_create(parent);
  lv_obj_set_pos(button, x, 94);
  lv_obj_set_size(button, 116, 125);
  lv_obj_set_style_radius(button, 30, 0);
  lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
  lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(button, 1, 0);
  lv_obj_set_style_border_color(button, lv_color_white(), 0);
  lv_obj_set_style_border_opa(button, LV_OPA_20, 0);
  lv_obj_add_event_cb(button, clockModeChoiceEvent, LV_EVENT_CLICKED,
                      reinterpret_cast<void *>(choice));
  createOfficialTablerIcon(button, icon);
  return button;
}

void createClockModeSelector() {
  clockModeSelector = lv_obj_create(appMenu);
  lv_obj_remove_style_all(clockModeSelector);
  lv_obj_set_size(clockModeSelector, APP_MENU_SIZE, APP_MENU_SIZE);
  lv_obj_set_pos(clockModeSelector, 0, 0);
  lv_obj_set_style_bg_color(clockModeSelector, lv_color_hex(0x080A0F), 0);
  lv_obj_set_style_bg_opa(clockModeSelector, LV_OPA_90, 0);
  lv_obj_clear_flag(clockModeSelector, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(clockModeSelector, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t *panel = lv_obj_create(clockModeSelector);
  lv_obj_set_size(panel, 420, 310);
  lv_obj_center(panel);
  lv_obj_set_style_radius(panel, 38, 0);
  lv_obj_set_style_bg_color(panel, lv_color_hex(0x171A22), 0);
  lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(panel, 1, 0);
  lv_obj_set_style_border_color(panel, lv_color_white(), 0);
  lv_obj_set_style_border_opa(panel, LV_OPA_20, 0);
  lv_obj_set_style_pad_all(panel, 0, 0);
  lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *title = lv_label_create(panel);
  lv_label_set_text(title, "Choose Clock Mode");
  lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
  lv_obj_set_style_text_color(title, lv_color_white(), 0);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

  // Symmetric 40 px side margins and a 28 px center gap. The buttons are
  // deliberately icon-only; artwork is generated from official Tabler PNGs.
  createClockModeButton(panel, 22, &tabler_photo, UI_ACCENT_BLUE, 0);
  createClockModeButton(panel, 152, &tabler_cloud, UI_ACCENT_MINT, 1);
  createClockModeButton(panel, 282, &tabler_clock, UI_ACCENT_AMBER, 2);
  personalLabel(panel, "相册", 50, 232, 66, 0xD5DEED);
  personalLabel(panel, "天气", 180, 232, 66, 0xD5DEED);
  personalLabel(panel, "指针", 310, 232, 66, 0xD5DEED);

  lv_obj_t *close = lv_btn_create(panel);
  lv_obj_set_size(close, 42, 42);
  lv_obj_align(close, LV_ALIGN_TOP_RIGHT, -12, 10);
  lv_obj_set_style_radius(close, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(close, LV_OPA_TRANSP, 0);
  lv_obj_add_event_cb(close, clockModeChoiceEvent, LV_EVENT_CLICKED,
                      reinterpret_cast<void *>(3));
  createOfficialTablerIcon(close, &tabler_x);

  lv_obj_add_flag(clockModeSelector, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t *createAppTile(lv_obj_t *parent, AppMenuItem item, uint8_t slot,
                        uint32_t color) {
  const int16_t column = slot % 2;
  const int16_t row = slot / 2;
  lv_obj_t *button = lv_btn_create(parent);
  lv_obj_set_pos(button,
                 APP_MENU_TILE_LEFT + column * (APP_MENU_TILE_SIZE + APP_MENU_TILE_GAP_X),
                 APP_MENU_TILE_TOP + row * (APP_MENU_TILE_SIZE + APP_MENU_TILE_GAP_Y));
  lv_obj_set_size(button, APP_MENU_TILE_SIZE, APP_MENU_TILE_SIZE);
  lv_obj_set_style_radius(button, 38, LV_PART_MAIN);
  lv_obj_set_style_bg_color(button, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
  lv_obj_set_style_border_color(button, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
  lv_obj_set_style_border_opa(button, LV_OPA_20, LV_PART_MAIN);
  lv_obj_set_style_shadow_width(button, 18, LV_PART_MAIN);
  lv_obj_set_style_shadow_opa(button, LV_OPA_20, LV_PART_MAIN);
  lv_obj_set_style_bg_color(button, lv_color_hex(0xFFFFFF),
                            LV_PART_MAIN | LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(button, LV_OPA_30, LV_PART_MAIN | LV_STATE_PRESSED);
  lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(button, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(button, appMenuItemEvent, LV_EVENT_CLICKED,
                      reinterpret_cast<void *>(static_cast<uintptr_t>(item)));
  return button;
}

void createTablerAppIcon(lv_obj_t *button, const lv_img_dsc_t *icon) {
  lv_obj_t *image = lv_img_create(button);
  lv_img_set_src(image, icon);
  lv_obj_center(image);
  lv_obj_set_style_img_recolor(image, lv_color_white(), 0);
  lv_obj_set_style_img_recolor_opa(image, LV_OPA_COVER, 0);
  lv_obj_clear_flag(image, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
}

void drawPersonalAppIcon(lv_event_t *event) {
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_target(event), &area);
  auto *ctx = lv_event_get_draw_ctx(event);
  lv_draw_line_dsc_t style;
  lv_draw_line_dsc_init(&style);
  style.color = lv_color_white();
  style.width = 4;
  style.round_start = style.round_end = 1;
  auto stroke = [&](std::initializer_list<lv_point_t> points) {
    for (auto point = points.begin() + 1; point != points.end(); ++point) {
      const lv_point_t a{static_cast<lv_coord_t>(area.x1 + (point - 1)->x),
                         static_cast<lv_coord_t>(area.y1 + (point - 1)->y)};
      const lv_point_t b{static_cast<lv_coord_t>(area.x1 + point->x),
                         static_cast<lv_coord_t>(area.y1 + point->y)};
      lv_draw_line(ctx, &style, &a, &b);
    }
  };
  const auto item = static_cast<AppMenuItem>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  switch (item) {
    case APP_MENU_QUOTE:
      stroke({{8, 12}, {64, 12}, {64, 49}, {39, 49}, {23, 61}, {23, 49}, {8, 49}, {8, 12}});
      stroke({{27, 24}, {22, 30}, {22, 36}, {30, 36}, {30, 30}, {22, 30}});
      stroke({{46, 24}, {41, 30}, {41, 36}, {49, 36}, {49, 30}, {41, 30}});
      break;
    case APP_MENU_XIAOZHI:
      stroke({{36, 15}, {36, 6}, {42, 6}});
      stroke({{16, 17}, {56, 17}, {65, 26}, {65, 51}, {56, 60}, {16, 60}, {7, 51}, {7, 26}, {16, 17}});
      stroke({{20, 38}, {24, 33}, {28, 38}});
      stroke({{44, 38}, {48, 33}, {52, 38}});
      stroke({{30, 46}, {36, 49}, {42, 46}});
      break;
    case APP_MENU_LEVEL:
      stroke({{7, 23}, {65, 23}, {65, 50}, {7, 50}, {7, 23}});
      stroke({{28, 36}, {31, 31}, {41, 31}, {44, 36}, {41, 42}, {31, 42}, {28, 36}});
      stroke({{18, 32}, {18, 41}});
      stroke({{54, 32}, {54, 41}});
      break;
    case APP_MENU_WOODEN_FISH:
      stroke({{8, 48}, {12, 35}, {24, 26}, {40, 23}, {55, 28}, {61, 39}, {57, 51}, {47, 57}, {19, 57}, {8, 48}});
      stroke({{28, 46}, {39, 40}, {55, 39}});
      stroke({{63, 9}, {49, 20}});
      break;
    case APP_MENU_BIRTHDAY_GIFT:
      stroke({{11, 35}, {11, 61}, {61, 61}, {61, 35}});
      stroke({{7, 23}, {65, 23}, {65, 35}, {7, 35}, {7, 23}});
      stroke({{36, 23}, {36, 61}});
      stroke({{36, 23}, {21, 20}, {16, 12}, {21, 7}, {29, 10}, {36, 23}, {43, 10}, {51, 7}, {56, 12}, {51, 20}, {36, 23}});
      break;
    default: break;
  }
}

void createPersonalAppIcon(lv_obj_t *button, AppMenuItem item, const char *name) {
  auto *icon = lv_obj_create(button);
  lv_obj_remove_style_all(icon);
  lv_obj_set_size(icon, 73, 68);
  lv_obj_align(icon, LV_ALIGN_CENTER, 0, -16);
  lv_obj_clear_flag(icon, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(icon, drawPersonalAppIcon, LV_EVENT_DRAW_MAIN,
                      reinterpret_cast<void *>(static_cast<uintptr_t>(item)));
  auto *label = personalLabel(button, name, 0, 0, LV_SIZE_CONTENT, 0xFFFFFF);
  lv_obj_align(label, LV_ALIGN_CENTER, 0, 42);
}

void createAppMenu() {
  lv_obj_t *screen = lv_scr_act();
  appMenu = lv_obj_create(screen);
  lv_obj_remove_style_all(appMenu);
  lv_obj_set_pos(appMenu, 0, 0);
  lv_obj_set_size(appMenu, APP_MENU_SIZE, APP_MENU_SIZE);
  lv_obj_set_style_bg_color(appMenu, lv_color_hex(0x101114), 0);
  lv_obj_set_style_bg_opa(appMenu, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(appMenu, 0, 0);
  lv_obj_set_style_pad_all(appMenu, 0, 0);
  lv_obj_clear_flag(appMenu, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(appMenu, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(appMenu, mainUiGestureEvent, LV_EVENT_GESTURE, nullptr);

  for (uint8_t i = 0; i < APP_MENU_PAGE_COUNT; ++i) {
    appMenuPages[i] = lv_obj_create(appMenu);
    lv_obj_remove_style_all(appMenuPages[i]);
    lv_obj_set_size(appMenuPages[i], APP_MENU_SIZE, APP_MENU_SIZE);
    lv_obj_set_pos(appMenuPages[i], 0, 0);
    lv_obj_clear_flag(appMenuPages[i], LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(appMenuPages[i],
                    LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  }

  lv_obj_t *clockButton = createAppTile(
    appMenuPages[0], APP_MENU_CLOCK, 0, UI_ACCENT_AMBER);
  createTablerAppIcon(clockButton, &tabler_clock);
  lv_obj_t *videoButton = createAppTile(
    appMenuPages[0], APP_MENU_VIDEO, 1, UI_ACCENT_BILIBILI);
  createTablerAppIcon(videoButton, &tabler_device_tv);
  lv_obj_t *settingsTile = createAppTile(
    appMenuPages[0], APP_MENU_SETTINGS, 2, 0x6B7280);
  createTablerAppIcon(settingsTile, &tabler_adjustments);
  lv_obj_t *weatherButton = createAppTile(
    appMenuPages[0], APP_MENU_WEATHER, 3, UI_ACCENT_BLUE);
  createTablerAppIcon(weatherButton, &tabler_cloud);

  lv_obj_t *calendarButton = createAppTile(
    appMenuPages[1], APP_MENU_CALENDAR, 0, UI_ACCENT_BLUE);
  createTablerAppIcon(calendarButton, &tabler_calendar);
  lv_obj_t *alarmButton = createAppTile(
    appMenuPages[1], APP_MENU_ALARM, 1, UI_ACCENT_ROSE);
  createTablerAppIcon(alarmButton, &tabler_alarm);
  lv_obj_t *musicButton = createAppTile(
    appMenuPages[1], APP_MENU_MUSIC, 2, UI_ACCENT_VIOLET);
  createTablerAppIcon(musicButton, &tabler_music);
  lv_obj_t *quoteButton = createAppTile(appMenuPages[1], APP_MENU_QUOTE, 3, 0x99724A);
  createPersonalAppIcon(quoteButton, APP_MENU_QUOTE, "每日一言");

  auto *xiaoTile = createAppTile(appMenuPages[2], APP_MENU_XIAOZHI, 0, 0x316C8B);
  createPersonalAppIcon(xiaoTile, APP_MENU_XIAOZHI, "小智 AI");
  auto *levelTile = createAppTile(appMenuPages[2], APP_MENU_LEVEL, 1, 0x326658);
  createPersonalAppIcon(levelTile, APP_MENU_LEVEL, "水平仪");
  auto *fishTile = createAppTile(appMenuPages[2], APP_MENU_WOODEN_FISH, 2, 0x854E31);
  createPersonalAppIcon(fishTile, APP_MENU_WOODEN_FISH, "电子木鱼");
  auto *giftTile = createAppTile(appMenuPages[2], APP_MENU_BIRTHDAY_GIFT, 3, 0xA45370);
  createPersonalAppIcon(giftTile, APP_MENU_BIRTHDAY_GIFT, "生日礼盒");

  for (uint8_t i = 0; i < APP_MENU_PAGE_COUNT; ++i) {
    appMenuPageDots[i] = lv_obj_create(appMenu);
    lv_obj_remove_style_all(appMenuPageDots[i]);
    lv_obj_set_style_radius(appMenuPageDots[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(appMenuPageDots[i], lv_color_white(), 0);
    lv_obj_align(appMenuPageDots[i], LV_ALIGN_BOTTOM_MID, 18 * static_cast<int>(i) - 9 * (APP_MENU_PAGE_COUNT - 1), -13);
    lv_obj_clear_flag(appMenuPageDots[i],
                      LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  }
  updateAppMenuPageVisibility();
  createClockModeSelector();
  createWifiSetupPage();

  lv_obj_add_flag(appMenu, LV_OBJ_FLAG_HIDDEN);
  createCalendarPage(screen);
  createMusicPage(screen);
  createQuotePage(screen);
  createXiaozhiPage(screen);
  createDesktopPages(screen);
  createSwitcher(screen);
  createWeatherWallpaperPage(screen);
  createWeatherInfoPage(screen);
}
