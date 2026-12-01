// Power-key handling and low-power clock mode.
// Included once by 08_LVGL_Clock.ino inside its private namespace.

constexpr uint16_t LOW_POWER_PARTIAL_LONG_START = 40;
constexpr uint16_t LOW_POWER_PARTIAL_LONG_END = 439;
constexpr uint16_t LOW_POWER_PARTIAL_SHORT_START = 144;
constexpr uint16_t LOW_POWER_PARTIAL_SHORT_END = 335;

bool lowPowerPanelModeActive = false;
bool lowPowerPanelSleeping = false;

#include "clock_sleep_display.inc"

bool anyAlarmEnabled() {
  for (bool enabled : alarmEnabled) {
    if (enabled) return true;
  }
  return false;
}

void writeLowPowerPanelBrightness(uint8_t brightness) {
  bus->beginWrite();
  bus->writeC8D8(CO5300_W_WDBRIGHTNESSVALAOD, brightness);
  bus->endWrite();
}

void setLowPowerPartialWindow() {
  // Quarter turns still transpose the framebuffer in software; 180 degrees is
  // supplied by the CO5300 axis-flip bits. The centered partial window is
  // invariant under that 180-degree flip, but must swap axes for 90/270.
  const bool quarterTurn =
    displayRotation == LV_DISP_ROT_90 || displayRotation == LV_DISP_ROT_270;
  const uint16_t xStart = quarterTurn ? LOW_POWER_PARTIAL_SHORT_START
                                      : LOW_POWER_PARTIAL_LONG_START;
  const uint16_t xEnd = quarterTurn ? LOW_POWER_PARTIAL_SHORT_END
                                    : LOW_POWER_PARTIAL_LONG_END;
  const uint16_t yStart = quarterTurn ? LOW_POWER_PARTIAL_LONG_START
                                      : LOW_POWER_PARTIAL_SHORT_START;
  const uint16_t yEnd = quarterTurn ? LOW_POWER_PARTIAL_LONG_END
                                    : LOW_POWER_PARTIAL_SHORT_END;

  // With this module's MADCTL setting, PTLAR receives the visible X range and
  // PTLAC receives the visible Y range (confirmed by the standalone test).
  bus->beginWrite();
  bus->writeC8D16D16(CO5300_W_PTLAR, xStart, xEnd);
  bus->writeC8D16D16(CO5300_W_PTLAC, yStart, yEnd);
  bus->endWrite();
}

void enableLowPowerPanelMode(uint8_t brightness) {
  if (sleep_keys::isAnalog(sleepDisplay) || sleepDisplay == sleep_keys::Display::Album) return;
  setLowPowerPartialWindow();
  bus->sendCommand(CO5300_C_PTLON);
  writeLowPowerPanelBrightness(brightness);
  bus->sendCommand(CO5300_C_AODMON);
  lowPowerPanelModeActive = true;
}

void disableLowPowerPanelMode() {
  if (!lowPowerPanelModeActive) return;
  bus->sendCommand(CO5300_C_AODMOFF);
  delay(5);
  bus->sendCommand(CO5300_C_NORON);
  delay(5);
  lowPowerPanelModeActive = false;
}

// The board routes PWRON through T1 to SYS_OUT on GPIO16. It is high when
// PWR is held. BOOT and KEY are active low, so use a separate RTC wake source.
constexpr gpio_num_t SLEEP_POWER_KEY = GPIO_NUM_16;
constexpr uint64_t SLEEP_BOOT_BIT = 1ULL << IMAGE_PREVIOUS_KEY_PIN;
constexpr uint64_t SLEEP_KEY_BIT = 1ULL << IMAGE_NEXT_KEY_PIN;
constexpr uint64_t LOW_POWER_KEY_WAKE_MASK = SLEEP_BOOT_BIT | SLEEP_KEY_BIT;
uint64_t heldSleepKeys = 0;
uint64_t armedSleepKeys = 0;
bool sleepPowerRtcWake = false;
bool ignoreSleepPowerPress = false;
uint32_t sleepPowerReleaseAt = 0;

uint64_t readSleepNavigationKeys() {
  return (digitalRead(IMAGE_PREVIOUS_KEY_PIN) == LOW ? SLEEP_BOOT_BIT : 0) |
         (digitalRead(IMAGE_NEXT_KEY_PIN) == LOW ? SLEEP_KEY_BIT : 0);
}

void armSleepNavigationKeys(uint64_t mask) {
  if (mask == armedSleepKeys) return;
  esp_sleep_disable_ext1_wakeup_io(0);
  armedSleepKeys = 0;
  if (!mask) return;
  const esp_err_t result = esp_sleep_enable_ext1_wakeup_io(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  if (result == ESP_OK) armedSleepKeys = mask;
  else Serial.printf("Standby navigation wake setup: %s\n", esp_err_to_name(result));
}

void enableLowPowerKeyWakeup() {
  pinMode(IMAGE_PREVIOUS_KEY_PIN, INPUT_PULLUP);
  pinMode(IMAGE_NEXT_KEY_PIN, INPUT_PULLUP);
  pinMode(SLEEP_POWER_KEY, INPUT);
  gpio_wakeup_disable(static_cast<gpio_num_t>(IMAGE_PREVIOUS_KEY_PIN));
  gpio_wakeup_disable(static_cast<gpio_num_t>(IMAGE_NEXT_KEY_PIN));
  esp_sleep_disable_ext1_wakeup_io(0);
  armedSleepKeys = 0;
  heldSleepKeys = readSleepNavigationKeys();
  armSleepNavigationKeys(LOW_POWER_KEY_WAKE_MASK & ~heldSleepKeys);
  sleepPowerRtcWake = esp_sleep_enable_ext0_wakeup(SLEEP_POWER_KEY, 1) == ESP_OK;
  if (!sleepPowerRtcWake) Serial.println("Standby PWR wake falling back to timer polling");
}

void disableLowPowerKeyWakeup() {
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT0);
  esp_sleep_disable_ext1_wakeup_io(0);
  armedSleepKeys = 0;
  heldSleepKeys = 0;
  sleepPowerRtcWake = false;
  gpio_wakeup_disable(static_cast<gpio_num_t>(IMAGE_PREVIOUS_KEY_PIN));
  gpio_wakeup_disable(static_cast<gpio_num_t>(IMAGE_NEXT_KEY_PIN));
}

enum class LowPowerRestoreApp : uint8_t {
  Album, AppMenu, Calendar, Quote, Xiaozhi, Analog, Alarm, Music, Weather, WeatherInfo,
  Level, WoodenFish, BirthdayGift
};

LowPowerRestoreApp lowPowerRestoreApp = LowPowerRestoreApp::Album;
bool lowPowerRestoreControlPanel = false;
bool lowPowerRestoreVideo = false;
uint32_t lowPowerWeatherSince = 0;

void resetLowPowerInputState() {
  // A light-sleep transition can interrupt LVGL between PRESSED and RELEASED.
  // Reset both our gesture latches and LVGL's active object so the first touch
  // after wake cannot finish a stale swipe or click a tile on menu page two.
  touchCurrentlyPressed = false;
  cancelSwitcherTouch();
  gestureStartX = -1;
  gestureStartY = -1;
  gestureLastX = -1;
  gestureLastY = -1;
  weatherTouchGestureDirection = LV_DIR_NONE;
  weatherTouchGestureStartY = -1;
  appMenuPageStepRequested = 0;
  appMenuClickSuppressedUntil = 0;
  for (lv_indev_t *input = lv_indev_get_next(nullptr); input;
       input = lv_indev_get_next(input))
    lv_indev_reset(input, nullptr);
}

void captureLowPowerRestoreLocation() {
  lowPowerRestoreControlPanel = controlPanelVisible;
  lowPowerRestoreVideo = weatherPageVisible && videoPlayerModeActive();
  if (analogClockVisible) lowPowerRestoreApp = LowPowerRestoreApp::Analog;
  else if (weatherInfoPageVisible) lowPowerRestoreApp = LowPowerRestoreApp::WeatherInfo;
  else if (weatherPageVisible) lowPowerRestoreApp = LowPowerRestoreApp::Weather;
  else if (musicPageVisible) lowPowerRestoreApp = LowPowerRestoreApp::Music;
  else if (alarmPageVisible) lowPowerRestoreApp = LowPowerRestoreApp::Alarm;
  else if (calendarPageVisible) lowPowerRestoreApp = LowPowerRestoreApp::Calendar;
  else if (quotePageVisible) lowPowerRestoreApp = LowPowerRestoreApp::Quote;
  else if (xiaozhiPageVisible) lowPowerRestoreApp = LowPowerRestoreApp::Xiaozhi;
  else if (levelPageVisible) lowPowerRestoreApp = LowPowerRestoreApp::Level;
  else if (woodenFishPageVisible) lowPowerRestoreApp = LowPowerRestoreApp::WoodenFish;
  else if (birthdayGiftPageVisible) lowPowerRestoreApp = LowPowerRestoreApp::BirthdayGift;
  else if (appMenuVisible) lowPowerRestoreApp = LowPowerRestoreApp::AppMenu;
  else lowPowerRestoreApp = LowPowerRestoreApp::Album;
}

void restoreLowPowerLocation() {
  controlPanelSuspendedWeather = false;
  controlPanelSuspendedMusic = false;
  controlPanelMusicWasPlaying = false;
  switch (lowPowerRestoreApp) {
    case LowPowerRestoreApp::AppMenu:
      updateAppMenuPageVisibility();
      showAppMenu(false);
      break;
    case LowPowerRestoreApp::Quote: showQuotePage(); break;
    case LowPowerRestoreApp::Analog: showAnalogClock(); break;
    case LowPowerRestoreApp::Xiaozhi: showXiaozhiPage(); break;
    case LowPowerRestoreApp::Level: showLevelPage(); break;
    case LowPowerRestoreApp::WoodenFish: showWoodenFishPage(); break;
    case LowPowerRestoreApp::BirthdayGift: showBirthdayGiftPage(); break;
    case LowPowerRestoreApp::Calendar: showCalendarPage(false); break;
    case LowPowerRestoreApp::Alarm: showAlarmPage(false); break;
    case LowPowerRestoreApp::Music: showMusicPage(false); break;
    case LowPowerRestoreApp::Weather:
      if (lowPowerRestoreVideo) showVideoPlayerPage(false);
      else showWeatherWallpaperPage(false);
      break;
    case LowPowerRestoreApp::WeatherInfo: showWeatherInfoPage(false); break;
    default: break;
  }
  if (lowPowerRestoreControlPanel &&
      lowPowerRestoreApp != LowPowerRestoreApp::AppMenu)
    showControlPanel(false);
}

void markUserActivity() {
  lastUserActivityAt = millis();
}

void checkAutoSleep() {
  if (lowPowerMode || screenFadeTransitionActive || alarmAlertVisible || !lastUserActivityAt) return;
  if (desktopSleepRequested) {
    desktopSleepRequested = false;
    enterLowPowerClockMode();
    return;
  }
  if (batteryLowSampleCount >= 3 && !power.isVbusIn()) {
    batteryForcedSleep = true;
    enterLowPowerClockMode();
    if (!lowPowerMode) batteryForcedSleep = false;
    batteryLowSampleCount = 0;
    return;
  }
  if (lowPowerWeatherStandby) {
    if (desktopSettings.sleepAfter &&
        millis() - lowPowerWeatherSince >= desktopSettings.sleepAfter * 60000UL)
      enterLowPowerClockMode(true);
    return;
  }
  if (desktopStandbyVisible) {
    if (desktopSettings.sleepAfter &&
        millis() - desktopStandbyAt >= desktopSettings.sleepAfter * 60000UL)
      enterLowPowerClockMode();
    return;
  }
  const bool configuring = appMenuVisible && wifiSetupPage &&
    !lv_obj_has_flag(wifiSetupPage, LV_OBJ_FLAG_HIDDEN);
  if (!idleSleepEnabled || configuring || uploadFile || weatherPageVisible ||
      xiaozhiAudioOwned() || (musicGenerator && !musicPaused)) return;
  if (millis() - lastUserActivityAt >= idleSleepMinutes * 60000UL)
    enterDesktopStandby();
}

bool sleepBirthdayWakeEnabled() { return !batteryForcedSleep && birthdayRemindersEnabled(); }

bool isNightMinute(uint16_t minuteOfDay) {
  if (nightStartMinute == nightEndMinute) return false;
  if (nightStartMinute < nightEndMinute) {
    return minuteOfDay >= nightStartMinute && minuteOfDay < nightEndMinute;
  }
  return minuteOfDay >= nightStartMinute || minuteOfDay < nightEndMinute;
}

uint8_t standbyBrightnessForMinute(uint16_t minuteOfDay) {
  const uint8_t day = (desktopSettings.standbyBrightness * 255 + 50) / 100;
  return isNightMinute(minuteOfDay) ? (day * 3 + 2) / 5 : day;
}

uint8_t sleepBrightnessForCurrentTime() {
  RTC_DateTime current;
  if (!rtcReady || !rtcTimeValid || !readRtcTime(current))
    return (desktopSettings.standbyBrightness * 255 + 50) / 100;
  const uint16_t minuteOfDay = current.getHour() * 60U + current.getMinute();
  return standbyBrightnessForMinute(minuteOfDay);
}

void setSleepDisplay(sleep_keys::Display display) {
  createSleepDisplay();
  if (display == sleepDisplay && (display != sleep_keys::Display::Off || lowPowerPanelSleeping))
    return;
  disableLowPowerPanelMode();
  hideSleepDisplay();
  sleepDisplay = display;
  if (display == sleep_keys::Display::Off) {
    gfx->setBrightness(0);
    gfx->displayOff();
    lowPowerPanelSleeping = true;
    return;
  }

  if (lowPowerPanelSleeping) {
    gfx->setBrightness(0);
    gfx->displayOn();
    lowPowerPanelSleeping = false;
  }
  if (sleep_keys::isAnalog(display)) {
    showSleepAnalog(display);
  } else if (display == sleep_keys::Display::Album) {
    showSleepAlbum();
  } else {
    lv_obj_set_style_bg_color(lv_scr_act(), lv_color_black(), 0);
    lv_obj_clear_flag(sleepDigitalText, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(sleepDigitalText);
    lv_label_set_text(sleepDigitalText, "--:--:--");
    RTC_DateTime current;
    if (rtcReady && rtcTimeValid && readRtcTime(current)) updateSleepDisplayTime(current);
  }
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);
  gfx->setBrightness(currentSleepBrightness);
  enableLowPowerPanelMode(currentSleepBrightness);
  lowPowerNextClockPollAt = millis();
}

void enterLowPowerClockMode(bool forceSecondsClock) {
  if (lowPowerMode) return;
  const bool fromWeatherStandby = lowPowerWeatherStandby;
  leaveDesktopStandby(false);
  if (!fromWeatherStandby) {
    sleepAlbumHasPhoto = backgroundImage && !lv_obj_has_flag(backgroundImage, LV_OBJ_FLAG_HIDDEN);
    captureLowPowerRestoreLocation();
  }
  dismissSwitcherForSystem();
  hideBatteryPage();
  hideAnalogClock(false);
  controlPanelWeatherRevealPending = false;
  beginScreenFade(fromWeatherStandby ? currentSleepBrightness : activeBrightness);
  currentSleepBrightness = sleepBrightnessForCurrentTime();
  lowPowerMode = true;
  Serial.println("Entering low-power clock mode");

  resetLowPowerInputState();
  hideControlPanel(false);
  hideAppMenu(false);
  stopBirthdayChime();
  hideCalendarPage(false, false);
  hideQuotePage(false);
  hideXiaozhiPage(false);
  hideLevelPage(false);
  hideWoodenFishPage(false);
  hideBirthdayGiftPage(false);
  hideAlarmPage(false, false);
  hideAlarmAlert();
  hideWeatherInfoPage(false, false);
  const bool weatherSdIdle = suspendWeatherWallpaperForLowPower();
  if (!weatherSdIdle) {
    // Sleeping or tearing down SPI while a FAT read is still inside the SD
    // driver is the failure mode that used to produce intermittent wake
    // freezes. Leave the device awake and recoverable instead.
    lowPowerMode = false;
    if (fromWeatherStandby) showWeatherWallpaperPage(false);
    else restoreLowPowerLocation();
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(nullptr);
    endScreenFade(fromWeatherStandby ? currentSleepBrightness : activeBrightness);
    Serial.println("Standby canceled: weather SD worker did not stop safely");
    return;
  }
  lowPowerWeatherStandby = false;
  hideMusicPage(false, false);
  suspendMusicForLowPower(weatherSdIdle);
  suspendImageKeys();
  enableLowPowerKeyWakeup();

  if (uploadFile) uploadFile.close();
  suspendClockNetwork();

  if (touchReady) {
    detachInterrupt(digitalPinToInterrupt(TP_INT));
    // Keep CST9217 powered and awake. Its sleep command changes the INT/RST
    // pad modes and has proven able to leave the shared I2C bus held after a
    // light-sleep wake or software restart.
    touchReady = false;
  }

  if (qmiReady) qmi.powerDown();

  if (pmuReady) {
    power.disableTemperatureMeasure();
    power.disableBattDetection();
    power.disableVbusVoltageMeasure();
    power.disableBattVoltageMeasure();
    power.disableSystemVoltageMeasure();
    power.setChargingLedMode(XPOWERS_CHG_LED_OFF);
    power.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    power.clearIrqStatus();
    if (!sleepPowerRtcWake)
      power.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ);
    // Leave ALDO1 enabled. On this board revision it cannot be treated as an
    // isolated audio-only rail; cycling it made wake restoration unreliable.
  }

  LittleFS.end();
  serviceAlarmSettingsSave(true);
  preferences.end();
  if (lvglTimer) esp_timer_stop(lvglTimer);

  lv_obj_t *screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
  lv_obj_set_style_bg_grad_dir(screen, LV_GRAD_DIR_NONE, 0);
  if (backgroundImage) lv_obj_add_flag(backgroundImage, LV_OBJ_FLAG_HIDDEN);
  if (timeBackground) lv_obj_add_flag(timeBackground, LV_OBJ_FLAG_HIDDEN);
  if (shadeObject) lv_obj_add_flag(shadeObject, LV_OBJ_FLAG_HIDDEN);
  if (dateLabel) lv_obj_add_flag(dateLabel, LV_OBJ_FLAG_HIDDEN);
  if (statusLabel) lv_obj_add_flag(statusLabel, LV_OBJ_FLAG_HIDDEN);
  if (addressLabel) lv_obj_add_flag(addressLabel, LV_OBJ_FLAG_HIDDEN);
  if (settingsButton) lv_obj_add_flag(settingsButton, LV_OBJ_FLAG_HIDDEN);
  if (timePanel) lv_obj_add_flag(timePanel, LV_OBJ_FLAG_HIDDEN);
  orientationFadeOutActive = false;
  orientationFadeInActive = false;
  orientationTransitionBlanked = false;
  orientationTransitionDeadlineMs = 0;
  orientationVideoReady = false;
  orientationUiReady = false;
  screenFadeTransitionActive = false;

  const uint32_t nowMs = millis();
  setSleepDisplay(fromWeatherStandby && !forceSecondsClock && !batteryForcedSleep ? sleep_keys::Display::Tech :
    (forceSecondsClock || sleepTimeDisplayEnabled) && !batteryForcedSleep ?
    sleep_keys::Display::Clock : sleep_keys::Display::Off);
  lowPowerNextClockPollAt = nowMs;
  lowPowerLastTick = nowMs;
  Serial.println("Low power: PWR wakes, BOOT opens seconds clock, KEY opens weather");
  Serial.flush();
}

void exitLowPowerClockMode(bool showWallpaperStandby = false) {
  if (!lowPowerMode) return;
  disableLowPowerKeyWakeup();
  hideSleepDisplay();
  sleepDisplay = sleep_keys::Display::Off;
  uint8_t fadeFromBrightness = currentSleepBrightness;
  if (lowPowerPanelSleeping) {
    fadeFromBrightness = 0;
    gfx->setBrightness(0);
    gfx->displayOn();
    lowPowerPanelSleeping = false;
  } else {
    disableLowPowerPanelMode();
    gfx->setBrightness(currentSleepBrightness);
  }

  beginScreenFade(fadeFromBrightness);
  lowPowerMode = false;
  batteryForcedSleep = false;
  markUserActivity();
  Serial.println("Standby wake: restoring normal mode");

  if (lvglTimer) esp_timer_start_periodic(lvglTimer, LVGL_TICK_MS * 1000);

  const bool i2cRecovered = recoverSharedI2cBus("standby wake");

  if (qmiReady && i2cRecovered) {
    qmi.powerOn();
    qmi.enableAccelerometer();
    lastOrientationCheck = 0;
  }

  if (touchPresent) {
    touchReady = false;
    resetLowPowerInputState();
    noInterrupts();
    touchPending = false;
    touchWakePollingFallback = true;
    interrupts();
    if (i2cRecovered) {
      pinMode(TP_INT, INPUT_PULLUP);
      attachInterrupt(digitalPinToInterrupt(TP_INT), onTouchInterrupt, FALLING);
      touchReady = true;
      Serial.println("Standby wake: touch interrupt restored");
    } else {
      touchWakePollingFallback = false;
      Serial.println("Standby wake: touch disabled because I2C is held low");
    }
  }

  if (pmuReady) {
    power.enableBattDetection();
    power.enableBattVoltageMeasure();
    power.setChargingLedMode(XPOWERS_CHG_LED_CTRL_CHG);
    power.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    power.clearIrqStatus();
    power.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ);
    power.enableIRQ(XPOWERS_AXP2101_PKEY_LONG_IRQ);
  }

  const bool fsReady = LittleFS.begin(false);
  if (!fsReady) Serial.println("LittleFS remount failed after low-power mode");
  loadSettings();
  initializeImageKeys();
  Serial.printf("Standby wake: inputs touch=%u fallback=%u, INT=%u, keys -/+=%u/%u\n",
                touchReady ? 1U : 0U,
                touchWakePollingFallback ? 1U : 0U,
                digitalRead(TP_INT) == HIGH ? 1U : 0U,
                digitalRead(IMAGE_PREVIOUS_KEY_PIN) == HIGH ? 1U : 0U,
                digitalRead(IMAGE_NEXT_KEY_PIN) == HIGH ? 1U : 0U);

  lv_obj_t *screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0x070A10), 0);
  lv_obj_set_style_bg_grad_color(screen, lv_color_hex(0x111A2C), 0);
  lv_obj_set_style_bg_grad_dir(screen, LV_GRAD_DIR_VER, 0);
  if (shadeObject) lv_obj_add_flag(shadeObject, LV_OBJ_FLAG_HIDDEN);
  if (statusLabel) lv_obj_add_flag(statusLabel, LV_OBJ_FLAG_HIDDEN);
  if (addressLabel) lv_obj_add_flag(addressLabel, LV_OBJ_FLAG_HIDDEN);
  if (settingsButton) lv_obj_add_flag(settingsButton, LV_OBJ_FLAG_HIDDEN);

  // loadSettings() has already reapplied the selected 48 px main-page font
  // and restored the normal time panel dimensions.
  lv_obj_set_style_bg_opa(timePanel, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_grad_dir(timePanel, LV_GRAD_DIR_NONE, 0);
  lv_obj_set_style_border_width(timePanel, 0, 0);
  lv_obj_set_style_shadow_width(timePanel, 0, 0);
  if (timeBackground) {
    lv_obj_clear_flag(timeBackground, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_set_style_bg_color(timePanel, lv_color_hex(0x101C2A), 0);
    lv_obj_set_style_bg_opa(timePanel, LV_OPA_20, 0);
    lv_obj_set_style_radius(timePanel, TIME_PANEL_RADIUS, 0);
  }
  lv_obj_align(timePanel, LV_ALIGN_TOP_LEFT, 24, 24);
  lv_obj_center(timeLabel);
  lv_obj_set_style_text_color(timeLabel, lv_color_white(), 0);
  // Screen-off standby hides both objects. Restoring their normal styles does
  // not clear LVGL's hidden flags, which previously left the album clock
  // missing until reboot after waking with the AOD time option disabled.
  lv_obj_set_style_text_opa(timeLabel, LV_OPA_COVER, 0);
  lv_obj_clear_flag(timeLabel, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(timePanel, LV_OBJ_FLAG_HIDDEN);
  if (fsReady) loadBackgroundImage();

  updateNetworkLabels();
  updateControlPanelStatus();
  updateClock();
  updateScreenOrientation(true);
  if (showWallpaperStandby) {
    lowPowerWeatherStandby = true;
    lowPowerWeatherSince = millis();
    weatherPageShowRequested = false;
    weatherPageHideRequested = false;
    showWeatherWallpaperPage(false);
    if (!weatherPageVisible) lowPowerWeatherStandby = false;
  }
  if (!lowPowerWeatherStandby) restoreLowPowerLocation();
  // showWeatherWallpaperPage() commits its LVGL layer before restarting the
  // direct-LCD worker. A second full-screen refresh here could repaint the
  // black video placeholder over its first decoded frame.
  if (lowPowerWeatherStandby ||
      (lowPowerRestoreApp == LowPowerRestoreApp::Weather && !lowPowerRestoreControlPanel))
    invalidateWeatherWallpaperStatus();
  else
    lv_obj_invalidate(screen);
  lv_timer_handler();
  endScreenFade(lowPowerWeatherStandby ? currentSleepBrightness : activeBrightness);
  if (lowPowerWeatherStandby) return;

  // Restore the independently selected radios after painting the foreground.
  resumeClockNetwork();
  const bool restoredLiveWeather =
    lowPowerRestoreApp == LowPowerRestoreApp::Weather &&
    !videoPlayerModeActive();
  if (wifiUserEnabled && restoredLiveWeather) {
    startWeatherNetworkService();
    queueWeatherRefreshKeepingCache();
    Serial.println("Standby wake: live weather refresh queued");
  }
  updateNetworkLabels();
  updateControlPanelStatus();
  Serial.println("Normal mode restored");
}

bool acceptStandbyNavigationKey() {
  static uint32_t acceptedAt = 0;
  const uint32_t now = millis();
  if (acceptedAt && now - acceptedAt < 300) return false;
  acceptedAt = now;
  return true;
}

void startWeatherStandbyFromDesktop() {
  enterLowPowerClockMode();
  if (lowPowerMode) exitLowPowerClockMode(true);
}

void leaveLowPowerWeatherStandby() {
  beginScreenFade(currentSleepBrightness);
  hideWeatherWallpaperPage(false, false);
  lowPowerWeatherStandby = false;
  resetLowPowerInputState();
  restoreLowPowerLocation();
  if (!(lowPowerRestoreApp == LowPowerRestoreApp::Weather && !lowPowerRestoreControlPanel))
    lv_obj_invalidate(lv_scr_act());
  lv_timer_handler();
  endScreenFade(activeBrightness);
  markUserActivity();
  resumeClockNetwork();
  if (wifiUserEnabled && weatherPageVisible && !videoPlayerModeActive())
    queueWeatherRefreshKeepingCache();
}

void pollPowerKey() {
  if (!pmuReady || lowPowerMode || millis() - lastPowerKeyCheck < 100) return;
  const uint32_t now = millis();
  lastPowerKeyCheck = now;
  // SYS_OUT wakes on the press; the PMIC can report a short press only after
  // release. Consume that same press once so it cannot immediately sleep again.
  if (ignoreSleepPowerPress) {
    if (digitalRead(SLEEP_POWER_KEY) == HIGH) {
      sleepPowerReleaseAt = 0;
      return;
    }
    if (sleepPowerReleaseAt == 0) sleepPowerReleaseAt = now;
    if (now - sleepPowerReleaseAt < 120) return;
    power.clearIrqStatus();
    ignoreSleepPowerPress = false;
    return;
  }
  power.getIrqStatus();
  const bool longPressed = power.isPekeyLongPressIrq();
  const bool shortPressed = power.isPekeyShortPressIrq();
  power.clearIrqStatus();
  if (longPressed) {
    serviceAlarmSettingsSave(true);
    stopXiaozhiSession();
    Serial.println("PWR long press: powering off");
    Serial.flush();
    power.shutdown();
    return;
  }
  if (shortPressed && alarmAlertVisible) { hideAlarmAlert(); return; }
  if (shortPressed && lowPowerWeatherStandby) { leaveLowPowerWeatherStandby(); return; }
  if (shortPressed && desktopStandbyVisible) { leaveDesktopStandby(false); return; }
  if (shortPressed) {
    // In the Video app the three physical keys are previous, play/pause and
    // next. Outside Video, the PMU key keeps its normal standby function.
    if (appSwitcherVisible) enterLowPowerClockMode();
    else if (xiaozhiPageVisible && !alarmAlertVisible) xiaozhiTalkKey();
    else if (musicPageVisible && !alarmAlertVisible) toggleMusicPause();
    else if (!toggleVideoPlayerPlayback()) enterLowPowerClockMode();
  }
}

bool handleLowPowerKey(uint64_t wakeBits = 0, bool powerWake = false) {
  const uint64_t down = readSleepNavigationKeys();
  const uint64_t pressed = (wakeBits | down) & LOW_POWER_KEY_WAKE_MASK & ~heldSleepKeys;
  heldSleepKeys = (heldSleepKeys | pressed) & down;
  bool pwr = powerWake || digitalRead(SLEEP_POWER_KEY) == HIGH;
  if (!pwr && !sleepPowerRtcWake && pmuReady) {
    power.getIrqStatus();
    const bool forceOff = power.isPekeyLongPressIrq();
    pwr = power.isPekeyShortPressIrq();
    if (forceOff || pwr) power.clearIrqStatus();
    if (forceOff) {
      power.shutdown();
      return true;
    }
  }
  switch (sleep_keys::action(pwr, pressed & SLEEP_BOOT_BIT, pressed & SLEEP_KEY_BIT)) {
    case sleep_keys::Action::Wake:
      ignoreSleepPowerPress = true;
      sleepPowerReleaseAt = 0;
      exitLowPowerClockMode();
      return true;
    case sleep_keys::Action::ShowClock:
      setSleepDisplay(sleep_keys::Display::Clock);
      break;
    case sleep_keys::Action::ShowWeather: {
      if (!acceptStandbyNavigationKey()) break;
      const auto next = sleep_keys::nextAnalog(sleepDisplay);
      if (next == sleep_keys::Display::Off) {
        exitLowPowerClockMode(true);
        return true;
      }
      setSleepDisplay(next);
      break;
    }
    case sleep_keys::Action::None: break;
  }
  armSleepNavigationKeys(LOW_POWER_KEY_WAKE_MASK & ~heldSleepKeys);
  return false;
}

void runLowPowerClock() {
  const uint32_t nowMs = millis();
  const uint32_t elapsed = nowMs - lowPowerLastTick;
  lowPowerLastTick = nowMs;
  if (elapsed) lv_tick_inc(elapsed);

  if (handleLowPowerKey()) return;

  const bool reminders = anyAlarmEnabled() || sleepBirthdayWakeEnabled();
  const bool checkClock = rtcReady && rtcTimeValid &&
    (sleepDisplay != sleep_keys::Display::Off || reminders);
  bool refresh = false;
  if (checkClock &&
      static_cast<int32_t>(nowMs - lowPowerNextClockPollAt) >= 0) {
    lowPowerNextClockPollAt = nowMs + 1000;
    RTC_DateTime current;
    if (readRtcTime(current)) {
      const int8_t alarmIndex = matchingAlarmIndex(current);
      if (alarmIndex >= 0) {
        exitLowPowerClockMode();
        showAlarmAlert(static_cast<uint8_t>(alarmIndex), current);
        return;
      }
      if (sleepBirthdayWakeEnabled() && birthdayReminderDue(current)) {
        if (lowPowerRestoreApp == LowPowerRestoreApp::Music || lowPowerRestoreApp == LowPowerRestoreApp::Weather) {
          lowPowerRestoreApp = LowPowerRestoreApp::AppMenu;
          lowPowerRestoreControlPanel = false;
        }
        exitLowPowerClockMode();
        serviceBirthdayCalendar();
        return;
      }
      lowPowerNextClockPollAt = nowMs + sleep_keys::clockDelay(sleepDisplay, reminders,
                                                              current.getSecond());
      refresh = sleepDisplay == sleep_keys::Display::Album ?
        updateSleepAlbumTime(current) : updateSleepDisplayTime(current);
      if (sleepDisplay != sleep_keys::Display::Off) {
        const uint16_t minuteOfDay =
          current.getHour() * 60U + current.getMinute();
        const uint8_t desiredBrightness = standbyBrightnessForMinute(minuteOfDay);
        if (desiredBrightness != currentSleepBrightness) {
          currentSleepBrightness = desiredBrightness;
          if (sleep_keys::isAnalog(sleepDisplay) || sleepDisplay == sleep_keys::Display::Album)
            gfx->setBrightness(currentSleepBrightness);
          else if (lowPowerPanelModeActive && !refresh)
            writeLowPowerPanelBrightness(currentSleepBrightness);
        }
      }
    }
  }

  if (refresh) {
    disableLowPowerPanelMode();
    lv_refr_now(nullptr);
    enableLowPowerPanelMode(currentSleepBrightness);
  }

  const uint32_t beforeSleep = millis();
  uint32_t nextWakeMs = UINT32_MAX;
  auto considerDeadline = [&](uint32_t deadline) {
    const int32_t delayMs = static_cast<int32_t>(deadline - beforeSleep);
    nextWakeMs = std::min(nextWakeMs, static_cast<uint32_t>(std::max<int32_t>(1, delayMs)));
  };
  if (checkClock) considerDeadline(lowPowerNextClockPollAt);
  if (!sleepPowerRtcWake || armedSleepKeys != LOW_POWER_KEY_WAKE_MASK)
    nextWakeMs = std::min<uint32_t>(nextWakeMs, heldSleepKeys ? 40 : 100);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
  if (nextWakeMs != UINT32_MAX)
    esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(nextWakeMs) * 1000ULL);

  const esp_err_t result = esp_light_sleep_start();
  const esp_sleep_wakeup_cause_t cause = result == ESP_OK ?
    esp_sleep_get_wakeup_cause() : ESP_SLEEP_WAKEUP_UNDEFINED;
  const uint64_t wakeBits = cause == ESP_SLEEP_WAKEUP_EXT1 ? esp_sleep_get_ext1_wakeup_status() : 0;
  // The SDK routes RTC wake inputs to the RTC mux before sleeping. Return the
  // pins to digital GPIO before sampling held keys or arming the next wake.
  if (sleepPowerRtcWake) rtc_gpio_deinit(SLEEP_POWER_KEY);
  rtc_gpio_deinit(static_cast<gpio_num_t>(IMAGE_PREVIOUS_KEY_PIN));
  rtc_gpio_deinit(static_cast<gpio_num_t>(IMAGE_NEXT_KEY_PIN));
  if (cause == ESP_SLEEP_WAKEUP_EXT0 || wakeBits || result != ESP_OK) {
    if (!handleLowPowerKey(wakeBits, cause == ESP_SLEEP_WAKEUP_EXT0) && result != ESP_OK)
      delay(10);
  }
}
