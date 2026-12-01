sleep_keys::Display sleepDisplay = sleep_keys::Display::Off;
lv_obj_t *sleepDigitalText = nullptr;

void createSleepDisplay() {
  if (sleepDigitalText) return;
  // Four-bit antialiasing and tabular figures fit the 400 px CO5300 AOD area.
  sleepDigitalText = personalLabel(lv_scr_act(), "--:--:--", 40, 186, 400, 0xEEEDE8,
                                   &lv_font_kameron_96);
  lv_label_set_long_mode(sleepDigitalText, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_align(sleepDigitalText, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_add_flag(sleepDigitalText, LV_OBJ_FLAG_HIDDEN);
}

void showSleepAnalog(sleep_keys::Display display) {
  if (!sleepAnalogDial) sleepAnalogDial = createAnalogDial(lv_scr_act(), 46, 358);
  sleepDialTheme = static_cast<uint8_t>(display) - static_cast<uint8_t>(sleep_keys::Display::Tech);
  lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(dialThemes[sleepDialTheme].backdrop), 0);
  refreshDialClock();
  lv_obj_clear_flag(sleepAnalogDial, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(sleepAnalogDial);
}

bool updateSleepDisplayTime(const RTC_DateTime &current) {
  if (sleep_keys::isAnalog(sleepDisplay)) {
    refreshDialClock();
    lv_obj_invalidate(sleepAnalogDial);
    return true;
  }
  if (sleepDisplay != sleep_keys::Display::Clock) return false;
  char text[9];
  snprintf(text, sizeof(text), "%02d:%02d:%02d", current.getHour(), current.getMinute(),
           current.getSecond());
  if (strcmp(lv_label_get_text(sleepDigitalText), text) == 0) return false;
  lv_label_set_text(sleepDigitalText, text);
  return true;
}

lv_obj_t *sleepAlbumPage = nullptr;
lv_obj_t *sleepAlbumPhoto = nullptr;
lv_obj_t *sleepAlbumTime = nullptr;
bool sleepAlbumHasPhoto = false;

bool updateSleepAlbumTime(const RTC_DateTime &current) {
  char text[6];
  snprintf(text, sizeof(text), "%02d:%02d", current.getHour(), current.getMinute());
  if (strcmp(lv_label_get_text(sleepAlbumTime), text) == 0) return false;
  lv_label_set_text(sleepAlbumTime, text);
  return true;
}

void showSleepAlbum() {
  if (!sleepAlbumPage) {
    sleepAlbumPage = createDesktopSurface(lv_scr_act(), 0x101821);
    sleepAlbumPhoto = lv_img_create(sleepAlbumPage);
    lv_obj_center(sleepAlbumPhoto);
    auto *panel = lv_obj_create(sleepAlbumPage);
    lv_obj_remove_style_all(panel);
    lv_obj_set_pos(panel, 22, 24);
    lv_obj_set_size(panel, 178, 64);
    lv_obj_set_style_bg_opa(panel, LV_OPA_70, 0);
    lv_obj_set_style_bg_color(panel, lv_color_black(), 0);
    lv_obj_set_style_radius(panel, 16, 0);
    sleepAlbumTime = personalLabel(panel, "--:--", 11, 7, 156, 0xFFFFFF, &lv_font_montserrat_48);
    lv_obj_set_style_text_align(sleepAlbumTime, LV_TEXT_ALIGN_CENTER, 0);
  }
  if (sleepAlbumHasPhoto && backgroundDescriptor.data) {
    lv_img_set_src(sleepAlbumPhoto, &backgroundDescriptor);
    lv_obj_clear_flag(sleepAlbumPhoto, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(sleepAlbumPhoto, LV_OBJ_FLAG_HIDDEN);
  }
  RTC_DateTime current;
  if (rtcReady && rtcTimeValid && readRtcTime(current)) updateSleepAlbumTime(current);
  lv_obj_clear_flag(sleepAlbumPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(sleepAlbumPage);
}

void hideSleepDisplay() {
  if (sleepAlbumPage) lv_obj_add_flag(sleepAlbumPage, LV_OBJ_FLAG_HIDDEN);
  if (sleepAnalogDial) lv_obj_add_flag(sleepAnalogDial, LV_OBJ_FLAG_HIDDEN);
  if (sleepDigitalText) lv_obj_add_flag(sleepDigitalText, LV_OBJ_FLAG_HIDDEN);
}
