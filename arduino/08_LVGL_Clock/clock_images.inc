// LittleFS photo album and the board's active-low +/- keys.
// Included once by 08_LVGL_Clock.ino inside its private namespace.

struct ImageKeyState {
  uint8_t pin;
  bool rawHigh;
  bool stableHigh;
  uint32_t changedAt;
};

ImageKeyState previousImageKey{IMAGE_PREVIOUS_KEY_PIN, true, true, 0};
ImageKeyState nextImageKey{IMAGE_NEXT_KEY_PIN, true, true, 0};
volatile bool nextImageKeyInterruptPending = false;
bool nextImageKeyInterruptAttached = false;
uint32_t lastNextImageKeyAcceptedAt = 0;
bool albumAutoSwitching = false;
uint8_t imageAlbumOrder[IMAGE_SLOT_COUNT] = {};
uint32_t imageAlbumRevision = 0;
uint32_t imageAlbumTokens[IMAGE_SLOT_COUNT] = {};

uint32_t advanceImageAlbumRevision() {
  if (!++imageAlbumRevision) ++imageAlbumRevision;
  return imageAlbumRevision;
}

void IRAM_ATTR onNextImageKeyInterrupt() {
  nextImageKeyInterruptPending = true;
}

bool takeNextImageKeyInterrupt() {
  noInterrupts();
  const bool pending = nextImageKeyInterruptPending;
  nextImageKeyInterruptPending = false;
  interrupts();
  return pending;
}

bool isValidImageFile(const char *path) {
  if (!path || !LittleFS.exists(path)) return false;
  File file = LittleFS.open(path, FILE_READ);
  const bool valid = file && file.size() == IMAGE_BYTES;
  if (file) file.close();
  return valid;
}

void saveImageHistory() {
  preferences.putUChar("img_count", imageCount);
  preferences.putUChar("img_head", imageHeadSlot);
  preferences.putUChar("img_current", imageCurrentSlot);
  preferences.putBytes("img_order", imageAlbumOrder, sizeof(imageAlbumOrder));
}

void imageAlbumNameKey(uint8_t slot, char (&key)[16]) {
  snprintf(key, sizeof(key), "img_name%u", slot);
}

String imageAlbumName(uint8_t slot) {
  char key[16];
  imageAlbumNameKey(slot, key);
  const String name = preferences.getString(key, "");
  if (name.length()) return name;
  char fallback[24];
  snprintf(fallback, sizeof(fallback), "照片 %u", slot + 1);
  return String(fallback);
}

bool setImageAlbumName(uint8_t slot, const String &name) {
  char key[16];
  imageAlbumNameKey(slot, key);
  const String oldName = preferences.getString(key, "");
  if (name == oldName) return true;
  const bool saved = name.length() ? preferences.putString(key, name) == name.length()
                                  : preferences.remove(key);
  if (saved) advanceImageAlbumRevision();
  return saved;
}

uint8_t imageAlbumIndex(uint8_t slot) {
  for (uint8_t index = 0; index < imageCount; ++index) {
    if (imageAlbumOrder[index] == slot) return index;
  }
  return imageCount;
}

void removeImageAlbumEntry(uint8_t slot) {
  const uint8_t index = imageAlbumIndex(slot);
  if (index == imageCount) return;
  --imageCount;
  memmove(&imageAlbumOrder[index], &imageAlbumOrder[index + 1], imageCount - index);
  imageAlbumOrder[imageCount] = IMAGE_SLOT_COUNT;
  imageAlbumTokens[slot] = 0;
  imageHeadSlot = imageCount ? imageAlbumOrder[imageCount - 1] : 0;
  if (imageCurrentSlot == slot) {
    imageCurrentSlot = imageHeadSlot;
    albumImageStepRequested = 0;
    imageReloadRequested = true;
  }
  advanceImageAlbumRevision();
}

void setImageAlbumCurrent(uint8_t slot) {
  if (imageCurrentSlot == slot) return;
  imageCurrentSlot = slot;
  preferences.putUChar("img_current", imageCurrentSlot);
  advanceImageAlbumRevision();
}

const char *currentImagePath() {
  if (!imageCount || imageCurrentSlot >= IMAGE_SLOT_COUNT) return nullptr;
  return IMAGE_SLOT_PATHS[imageCurrentSlot];
}

void initializeImageHistory() {
  imageHeadSlot = preferences.getUChar("img_head", 0) % IMAGE_SLOT_COUNT;
  imageCurrentSlot = preferences.getUChar("img_current", imageHeadSlot) % IMAGE_SLOT_COUNT;
  imageAlbumRevision = esp_random() | 1U;
  memset(imageAlbumOrder, IMAGE_SLOT_COUNT, sizeof(imageAlbumOrder));
  memset(imageAlbumTokens, 0, sizeof(imageAlbumTokens));

  bool validSlots[IMAGE_SLOT_COUNT] = {};
  bool hasValidSlot = false;
  for (uint8_t slot = 0; slot < IMAGE_SLOT_COUNT; ++slot) {
    validSlots[slot] = isValidImageFile(IMAGE_SLOT_PATHS[slot]);
    hasValidSlot |= validSlots[slot];
  }
  // Migrate a legacy image only when it can't replace an existing photo.
  if (!hasValidSlot && isValidImageFile(LEGACY_IMAGE_PATH)) {
    LittleFS.remove(IMAGE_SLOT_PATHS[0]);
    if (LittleFS.rename(LEGACY_IMAGE_PATH, IMAGE_SLOT_PATHS[0])) {
      validSlots[0] = true;
      Serial.println("Migrated legacy background into image history");
    }
  }

  imageCount = 0;
  uint8_t savedOrder[IMAGE_SLOT_COUNT];
  if (preferences.getBytesLength("img_order") == sizeof(savedOrder) &&
      preferences.getBytes("img_order", savedOrder, sizeof(savedOrder)) == sizeof(savedOrder)) {
    for (uint8_t slot : savedOrder) {
      if (slot >= IMAGE_SLOT_COUNT || !validSlots[slot]) continue;
      imageAlbumOrder[imageCount++] = slot;
      imageAlbumTokens[slot] = advanceImageAlbumRevision();
      validSlots[slot] = false;
    }
  }
  // Earlier builds stored only the head of the circular history. Keep its order.
  for (uint8_t offset = 1; offset <= IMAGE_SLOT_COUNT; ++offset) {
    const uint8_t slot = (imageHeadSlot + offset) % IMAGE_SLOT_COUNT;
    if (!validSlots[slot]) continue;
    imageAlbumOrder[imageCount++] = slot;
    imageAlbumTokens[slot] = advanceImageAlbumRevision();
  }
  imageHeadSlot = imageCount ? imageAlbumOrder[imageCount - 1] : 0;
  if (!imageAlbumTokens[imageCurrentSlot]) imageCurrentSlot = imageHeadSlot;
  if (albumImageLimit < imageCount) {
    albumImageLimit = imageCount;
    preferences.putUChar("album_limit", albumImageLimit);
  }
  saveImageHistory();
  Serial.printf("Image history ready: %u/%u (physical %u), slot %u\n",
                imageCount, albumImageLimit, IMAGE_SLOT_COUNT,
                imageCurrentSlot);
}

void initializeImageKeys() {
  // gpio_wakeup_disable() removes the wake source but does not guarantee that
  // the low-level wake interrupt and pad routing are back at their power-on
  // state. Reset both pads before installing the normal polling/edge paths.
  if (nextImageKeyInterruptAttached) {
    detachInterrupt(digitalPinToInterrupt(IMAGE_NEXT_KEY_PIN));
    nextImageKeyInterruptAttached = false;
  }
  gpio_intr_disable(static_cast<gpio_num_t>(IMAGE_PREVIOUS_KEY_PIN));
  gpio_intr_disable(static_cast<gpio_num_t>(IMAGE_NEXT_KEY_PIN));
  gpio_reset_pin(static_cast<gpio_num_t>(IMAGE_PREVIOUS_KEY_PIN));
  gpio_reset_pin(static_cast<gpio_num_t>(IMAGE_NEXT_KEY_PIN));
  pinMode(IMAGE_PREVIOUS_KEY_PIN, INPUT_PULLUP);
  pinMode(IMAGE_NEXT_KEY_PIN, INPUT_PULLUP);
  const bool previousHigh = digitalRead(IMAGE_PREVIOUS_KEY_PIN) == HIGH;
  const bool nextHigh = digitalRead(IMAGE_NEXT_KEY_PIN) == HIGH;
  previousImageKey = {IMAGE_PREVIOUS_KEY_PIN, previousHigh, previousHigh, millis()};
  nextImageKey = {IMAGE_NEXT_KEY_PIN, nextHigh, nextHigh, millis()};
  nextImageKeyInterruptPending = false;
  lastNextImageKeyAcceptedAt = 0;
  attachInterrupt(digitalPinToInterrupt(IMAGE_NEXT_KEY_PIN),
                  onNextImageKeyInterrupt, FALLING);
  nextImageKeyInterruptAttached = true;
  Serial.printf("Image keys ready: GPIO0 = previous (-), GPIO18 = next (+), levels %u/%u\n",
                previousHigh ? 1U : 0U, nextHigh ? 1U : 0U);
}

void suspendImageKeys() {
  if (nextImageKeyInterruptAttached) {
    detachInterrupt(digitalPinToInterrupt(IMAGE_NEXT_KEY_PIN));
    nextImageKeyInterruptAttached = false;
  }
  nextImageKeyInterruptPending = false;
}

bool showCurrentImage(bool fade) {
  if (fade) beginScreenFade(activeBrightness);
  const bool loaded = loadBackgroundImage();
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);
  if (fade) endScreenFade(activeBrightness);
  return loaded;
}

void selectAdjacentImage(int8_t direction) {
  if (!direction) return;
  if (!albumAutoSwitching) markUserActivity();
  nextAlbumAutoSwitchAt = albumAutoSwitchEnabled
    ? millis() + static_cast<uint32_t>(albumSwitchMinutes) * 60000UL : 0;
  if (imageCount < 2) {
    Serial.printf("Image key ignored: only %u cached image(s)\n", imageCount);
    return;
  }
  if (controlPanelVisible || appMenuVisible || calendarPageVisible || quotePageVisible || xiaozhiPageVisible || analogClockVisible || desktopStandbyVisible || batteryPageVisible ||
      levelPageVisible || woodenFishPageVisible || birthdayGiftPageVisible ||
      alarmPageVisible || musicPageVisible || weatherPageVisible) {
    Serial.println("Image key ignored: an overlay is open");
    return;
  }
  if (lowPowerMode) {
    Serial.println("Image key ignored: standby is active");
    return;
  }
  albumImageStepRequested = constrain(albumImageStepRequested + (direction > 0 ? 1 : -1), -4, 4);
}

void processAlbumImageStep() {
  if (!albumImageStepRequested) return;
  if (lowPowerMode || controlPanelVisible || appMenuVisible || appSwitcherVisible || alarmAlertVisible ||
      calendarPageVisible || quotePageVisible || xiaozhiPageVisible || analogClockVisible || desktopStandbyVisible || batteryPageVisible || alarmPageVisible || musicPageVisible ||
      levelPageVisible || woodenFishPageVisible || birthdayGiftPageVisible ||
      weatherPageVisible) {
    albumImageStepRequested = 0;
    return;
  }
  if (screenFadeTransitionActive) return;
  const int8_t direction = albumImageStepRequested > 0 ? 1 : -1;
  albumImageStepRequested -= direction;

  if (imageCount < 2) return;
  const uint8_t originalSlot = imageCurrentSlot;
  uint8_t index = imageAlbumIndex(originalSlot);
  for (uint8_t checked = 0; checked < imageCount; ++checked) {
    index = static_cast<uint8_t>((index + imageCount + direction) % imageCount);
    const uint8_t slot = imageAlbumOrder[index];
    if (slot != originalSlot && isValidImageFile(IMAGE_SLOT_PATHS[slot])) {
      imageCurrentSlot = slot;
      const bool loaded = loadBackgroundImage();
      imageCurrentSlot = originalSlot;
      if (!loaded) continue;
      setImageAlbumCurrent(slot);
      Serial.printf("Image selected: slot %u (%u cached)\n", slot, imageCount);
      return;
    }
  }
  if (backgroundImage && lv_obj_has_flag(backgroundImage, LV_OBJ_FLAG_HIDDEN)) loadBackgroundImage();
}

void serviceAlbumAutoSwitch() {
  if (!albumAutoSwitchEnabled || imageCount < 2 || lowPowerMode ||
      controlPanelVisible || appMenuVisible || calendarPageVisible || quotePageVisible || xiaozhiPageVisible || analogClockVisible || desktopStandbyVisible || batteryPageVisible ||
      levelPageVisible || woodenFishPageVisible || birthdayGiftPageVisible ||
      alarmPageVisible || musicPageVisible || weatherPageVisible ||
      screenFadeTransitionActive) {
    if (!albumAutoSwitchEnabled) nextAlbumAutoSwitchAt = 0;
    return;
  }
  const uint32_t now = millis();
  const uint32_t intervalMs = static_cast<uint32_t>(albumSwitchMinutes) * 60000UL;
  if (!nextAlbumAutoSwitchAt) {
    nextAlbumAutoSwitchAt = now + intervalMs;
    return;
  }
  if (static_cast<int32_t>(now - nextAlbumAutoSwitchAt) < 0) return;
  nextAlbumAutoSwitchAt = now + intervalMs;
  albumAutoSwitching = true;
  selectAdjacentImage(1);
  albumAutoSwitching = false;
}

void pollImageKey(ImageKeyState &key, int8_t direction) {
  const uint32_t now = millis();
  const bool rawHigh = digitalRead(key.pin) == HIGH;
  if (rawHigh != key.rawHigh) {
    key.rawHigh = rawHigh;
    key.changedAt = now;
    Serial.printf("Image key GPIO%u level: %s\n", key.pin,
                  rawHigh ? "released" : "pressed");
  }
  if (rawHigh == key.stableHigh || now - key.changedAt < IMAGE_KEY_DEBOUNCE_MS) return;

  key.stableHigh = rawHigh;
  if (!key.stableHigh) handleGlobalNavigationStep(direction);
}

void pollImageKeys() {
  if (lowPowerMode) return;
  pollImageKey(previousImageKey, -1);

  // GPIO18/Key3 has an external 10K pull-up and is active low. Capture its
  // falling edge in hardware so a short '+' press cannot be lost while the
  // main loop is servicing Wi-Fi, NTP, LVGL or a file operation. The regular
  // polling path below remains as a fallback and tracks the release state.
  if (takeNextImageKeyInterrupt()) {
    const uint32_t now = millis();
    if (lastNextImageKeyAcceptedAt == 0 ||
        now - lastNextImageKeyAcceptedAt >= IMAGE_KEY_DEBOUNCE_MS) {
      lastNextImageKeyAcceptedAt = now;
      nextImageKey.rawHigh = false;
      nextImageKey.stableHigh = false;
      nextImageKey.changedAt = now;
      Serial.println("Image key GPIO18 interrupt: next (+)");
      handleGlobalNavigationStep(1);
    }
  }
  pollImageKey(nextImageKey, 1);
}

uint8_t nextUploadImageSlot() {
  if (!imageCount) return 0;
  const uint8_t first = (imageHeadSlot + 1) % IMAGE_SLOT_COUNT;
  if (imageCount < albumImageLimit) {
    for (uint8_t checked = 0; checked < IMAGE_SLOT_COUNT; ++checked) {
      const uint8_t candidate = (first + checked) % IMAGE_SLOT_COUNT;
      if (!imageAlbumTokens[candidate]) return candidate;
    }
  }
  return imageAlbumOrder[0];
}

bool commitUploadedImageToHistory(const String &name) {
  const uint8_t destinationSlot = nextUploadImageSlot();
  const char *destinationPath = IMAGE_SLOT_PATHS[destinationSlot];
  const bool replacedExisting = LittleFS.exists(destinationPath);

  LittleFS.remove(IMAGE_BACKUP_PATH);
  if (replacedExisting && !LittleFS.rename(destinationPath, IMAGE_BACKUP_PATH)) {
    uploadError = "无法备份最旧图片";
    return false;
  }
  if (!LittleFS.rename(IMAGE_TEMP_PATH, destinationPath)) {
    if (replacedExisting) LittleFS.rename(IMAGE_BACKUP_PATH, destinationPath);
    uploadError = "无法保存新图片";
    return false;
  }
  LittleFS.remove(IMAGE_BACKUP_PATH);

  removeImageAlbumEntry(destinationSlot);
  imageAlbumOrder[imageCount++] = destinationSlot;
  imageAlbumTokens[destinationSlot] = advanceImageAlbumRevision();
  imageHeadSlot = destinationSlot;
  imageCurrentSlot = destinationSlot;
  if (!setImageAlbumName(destinationSlot, name)) {
    Serial.println("Unable to store photo name");
  }
  albumImageStepRequested = 0;
  nextAlbumAutoSwitchAt = 0;
  saveImageHistory();
  Serial.printf("Image cached in slot %u (%u/%u, physical %u)\n",
                destinationSlot, imageCount, albumImageLimit,
                IMAGE_SLOT_COUNT);
  return true;
}

bool deleteImageAlbumSlot(uint8_t slot) {
  if (slot >= IMAGE_SLOT_COUNT || !imageAlbumTokens[slot] ||
      !LittleFS.remove(IMAGE_SLOT_PATHS[slot])) return false;
  removeImageAlbumEntry(slot);
  setImageAlbumName(slot, "");
  nextAlbumAutoSwitchAt = 0;
  saveImageHistory();
  return true;
}

bool clearImageHistory() {
  bool cleared = true;
  for (uint8_t slot = 0; slot < IMAGE_SLOT_COUNT; ++slot) {
    if (LittleFS.exists(IMAGE_SLOT_PATHS[slot]) && !LittleFS.remove(IMAGE_SLOT_PATHS[slot])) {
      cleared = false;
      continue;
    }
    removeImageAlbumEntry(slot);
    setImageAlbumName(slot, "");
  }
  for (const char *path : {LEGACY_IMAGE_PATH, IMAGE_TEMP_PATH, IMAGE_BACKUP_PATH}) {
    if (LittleFS.exists(path) && !LittleFS.remove(path)) cleared = false;
  }
  nextAlbumAutoSwitchAt = 0;
  saveImageHistory();
  if (cleared) Serial.println("Image history cleared");
  return cleared;
}
