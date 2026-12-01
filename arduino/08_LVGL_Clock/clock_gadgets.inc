lv_obj_t *levelPage = nullptr;
lv_obj_t *levelBubble = nullptr;
lv_obj_t *levelHorizontal = nullptr;
lv_obj_t *levelVertical = nullptr;
lv_obj_t *levelStatus = nullptr;
bool levelSampleValid = false;
uint32_t levelSampleAt = 0;
float levelX = 0;
float levelY = 0;
int levelBubbleX = 0;
int levelBubbleY = 0;

bool gadgetPageUsable() {
  return !lowPowerMode && !desktopStandbyVisible && !alarmAlertVisible &&
         !batteryPageVisible && !appSwitcherVisible && !controlPanelVisible &&
         !controlPanelShowRequested && !screenFadeTransitionActive;
}

void setGadgetLabel(lv_obj_t *label, const char *text) {
  if (strcmp(lv_label_get_text(label), text)) lv_label_set_text(label, text);
}

void drawLevelDial(lv_event_t *event) {
  lv_area_t bounds;
  lv_obj_get_coords(lv_event_get_target(event), &bounds);
  lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
  const lv_point_t center = dialOffset({bounds.x1, bounds.y1}, 124, 124);
  drawDialDisc(ctx, center, 123, 0x223234, 0x455654, 1, 0x141F21);
  drawDialDisc(ctx, center, 105, 0x122423, 0x496964, 1);
  drawDialDisc(ctx, center, 68, 0x152A28, 0x345753, 1);
  drawDialDisc(ctx, center, 30, 0x193632, 0x527B70, 1);
  drawDialLine(ctx, dialOffset(center, -104, 0), dialOffset(center, 104, 0), 0x496965, 1);
  drawDialLine(ctx, dialOffset(center, 0, -104), dialOffset(center, 0, 104), 0x496965, 1);
  for (int i = 0; i < 24; ++i) {
    const bool axis = i % 6 == 0;
    drawDialLine(ctx, dialPoint(center, i / 24.0f, axis ? 108 : 114),
                 dialPoint(center, i / 24.0f, 119), axis ? 0xB0DED3 : 0x62837E, 2);
  }
}

void resetLevelReading(const char *status) {
  levelSampleValid = false;
  if (!lv_obj_has_flag(levelBubble, LV_OBJ_FLAG_HIDDEN))
    lv_obj_add_flag(levelBubble, LV_OBJ_FLAG_HIDDEN);
  setGadgetLabel(levelStatus, status);
  setGadgetLabel(levelHorizontal, "--");
  setGadgetLabel(levelVertical, "--");
}

bool levelAppWantsAcceleration() {
  return levelPageVisible && gadgetPageUsable();
}

void sampleLevelAcceleration(float x, float y, float z, uint32_t now) {
  if (!levelAppWantsAcceleration()) return;
  const auto reading = level_app::reading(x, y, z, static_cast<unsigned>(displayRotation));
  if (!reading.valid) return;

  const float weight = levelSampleValid && now - levelSampleAt <= 450 ? 0.24f : 1.0f;
  levelX += (reading.horizontal - levelX) * weight;
  levelY += (reading.vertical - levelY) * weight;
  levelSampleAt = now;
  levelSampleValid = true;

  const float inclination = hypotf(levelX, levelY);
  const float bubbleScale = 82.0f / max(12.0f, inclination);
  const int bubbleX = 106 + lroundf(levelX * bubbleScale);
  const int bubbleY = 106 - lroundf(levelY * bubbleScale);
  if (bubbleX != levelBubbleX || bubbleY != levelBubbleY) {
    levelBubbleX = bubbleX;
    levelBubbleY = bubbleY;
    lv_obj_set_pos(levelBubble, bubbleX, bubbleY);
  }
  if (lv_obj_has_flag(levelBubble, LV_OBJ_FLAG_HIDDEN))
    lv_obj_clear_flag(levelBubble, LV_OBJ_FLAG_HIDDEN);
  const bool flat = inclination <= level_app::levelTolerance;
  const auto color = lv_color_hex(flat ? 0xB2FDBD : 0x73E6CA);
  if (lv_obj_get_style_bg_color(levelBubble, 0).full != color.full)
    lv_obj_set_style_bg_color(levelBubble, color, 0);
  setGadgetLabel(levelStatus, flat ? "已水平" : "调整倾角");

  char angle[20];
  snprintf(angle, sizeof(angle), "%+.1f°", fabsf(levelX) < 0.05f ? 0.0f : levelX);
  setGadgetLabel(levelHorizontal, angle);
  snprintf(angle, sizeof(angle), "%+.1f°", fabsf(levelY) < 0.05f ? 0.0f : levelY);
  setGadgetLabel(levelVertical, angle);
}

void showLevelPage() {
  if (levelPageVisible || lowPowerMode) return;
  if (!levelPage) {
    levelPage = createDesktopSurface(lv_scr_act(), 0x10201F, appPageGestureEvent);
    personalLabel(levelPage, "水平仪", 32, 33, 216, 0xD8F8E6);
    personalButton(levelPage, "返回", 342, 22, 105, 0x34504B,
      [](lv_event_t *) { hideLevelPage(true); });

    lv_obj_t *dial = lv_obj_create(levelPage);
    lv_obj_remove_style_all(dial);
    lv_obj_set_pos(dial, 116, 94);
    lv_obj_set_size(dial, 248, 248);
    lv_obj_clear_flag(dial, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(dial, drawLevelDial, LV_EVENT_DRAW_MAIN, nullptr);
    levelBubble = lv_obj_create(dial);
    lv_obj_remove_style_all(levelBubble);
    lv_obj_set_size(levelBubble, 36, 36);
    lv_obj_set_style_radius(levelBubble, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(levelBubble, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(levelBubble, lv_color_hex(0x73E6CA), 0);
    lv_obj_set_style_border_color(levelBubble, lv_color_hex(0xD3FFF2), 0);
    lv_obj_set_style_border_width(levelBubble, 2, 0);
    lv_obj_clear_flag(levelBubble, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    auto *horizontal = personalLabel(levelPage, "横向", 30, 355, 206, 0xA4BFB7);
    auto *vertical = personalLabel(levelPage, "纵向", 244, 355, 206, 0xA4BFB7);
    levelHorizontal = personalLabel(levelPage, "", 30, 385, 206, 0xD8F8E6, &lv_font_montserrat_28);
    levelVertical = personalLabel(levelPage, "", 244, 385, 206, 0xD8F8E6, &lv_font_montserrat_28);
    levelStatus = personalLabel(levelPage, "", 25, 429, 430, 0xA7DCCA);
    for (auto *label : {horizontal, vertical, levelHorizontal, levelVertical, levelStatus})
      lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  }
  resetLevelReading(qmiReady ? "将设备平放" : "传感器不可用");
  levelSampleAt = millis();
  levelPageVisible = true;
  lv_obj_clear_flag(levelPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(levelPage);
}

void hideLevelPage(bool returnToMenu) {
  if (!levelPageVisible) return;
  levelPageVisible = false;
  lv_obj_add_flag(levelPage, LV_OBJ_FLAG_HIDDEN);
  if (returnToMenu) showAppMenu(false);
}

lv_obj_t *woodenFishPage = nullptr;
lv_obj_t *woodenFishArt = nullptr;
lv_obj_t *woodenFishCounter = nullptr;
lv_obj_t *woodenFishPulse = nullptr;
lv_obj_t *woodenFishSoundIcon = nullptr;
lv_obj_t *woodenFishSoundText = nullptr;
uint32_t woodenFishCount = 0;
uint32_t woodenFishTappedAt = 0;
uint32_t woodenFishAnimUpdatedAt = 0;
bool woodenFishAnimating = false;
bool woodenFishMuted = false;
bool woodenFishSoundRequested = false;
bool woodenFishAudioActive = false;
uint16_t woodenFishAudioFrame = 0;
uint16_t woodenFishTailFrame = 0;
uint16_t woodenFishTailStartFrame = 0;
uint32_t woodenFishAudioEndAt = 0;
uint32_t woodenFishLastWriteAt = 0;
constexpr uint32_t WOODEN_FISH_SAMPLE_RATE = 24000;
#include "src/personal/wooden_fish_classic.h"
constexpr uint16_t WOODEN_FISH_SAMPLE_COUNT = std::size(woodenFishStrike);

constexpr uint16_t WOODEN_FISH_WIDTH = 220;
constexpr uint16_t WOODEN_FISH_HEIGHT = 165;
constexpr size_t WOODEN_FISH_IMAGE_BYTES = WOODEN_FISH_WIDTH * WOODEN_FISH_HEIGHT * 3;
constexpr size_t WOODEN_FISH_MAX_FRAMES = WOODEN_FISH_SAMPLE_RATE * 2;
lv_img_dsc_t woodenFishCardImage = {};
int16_t *woodenFishCardAudio = nullptr;
uint16_t woodenFishCardFrames = 0;

uint8_t *loadWoodenFishAsset(const char *path, size_t requiredSize, size_t maximumSize, size_t &size) {
  File file = SD.open(path, FILE_READ);
  size = file ? file.size() : 0;
  if (!size || size > maximumSize || (requiredSize && size != requiredSize)) return nullptr;
  auto *data = static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!data) return nullptr;
  if (file.read(data, size) == size) return data;
  free(data);
  return nullptr;
}

void loadWoodenFishCardAssets() {
  if (!weatherWallpaperSdReadyForOtherUsers() || !mountMusicSd()) return;
  size_t size = 0;
  auto *image = loadWoodenFishAsset("/wooden-fish/fish.rgb565a", WOODEN_FISH_IMAGE_BYTES,
                                   WOODEN_FISH_IMAGE_BYTES, size);
  if (image) {
    woodenFishCardImage.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    woodenFishCardImage.header.w = WOODEN_FISH_WIDTH;
    woodenFishCardImage.header.h = WOODEN_FISH_HEIGHT;
    woodenFishCardImage.data_size = size;
    woodenFishCardImage.data = image;
  }

  auto *audio = loadWoodenFishAsset("/wooden-fish/strike.s16", 0,
                                   WOODEN_FISH_MAX_FRAMES * sizeof(int16_t), size);
  if (audio && size >= sizeof(int16_t) && size % sizeof(int16_t) == 0) {
    woodenFishCardAudio = reinterpret_cast<int16_t *>(audio);
    woodenFishCardFrames = size / sizeof(int16_t);
  } else {
    free(audio);
  }
}

void releaseWoodenFishCardAssets() {
  free(const_cast<uint8_t *>(woodenFishCardImage.data));
  woodenFishCardImage = {};
  free(woodenFishCardAudio);
  woodenFishCardAudio = nullptr;
  woodenFishCardFrames = 0;
}

bool woodenFishOwnsOutput() { return woodenFishAudioActive; }

void stopWoodenFishAudio() {
  woodenFishSoundRequested = false;
  if (!woodenFishAudioActive) return;
  woodenFishAudioActive = false;
  digitalWrite(AUDIO_PA_PIN, LOW);
  if (musicOutput) {
    musicOutput->stop();
    musicOutput->clearOnUnderrun(false);
    musicOutput->SetBuffers(MUSIC_I2S_DMA_BUFFER_COUNT, MUSIC_I2S_DMA_BUFFER_BYTES);
  }
}

void serviceWoodenFishAudio(uint32_t now) {
  if (!woodenFishPageVisible || woodenFishMuted || !gadgetPageUsable()) {
    stopWoodenFishAudio();
    return;
  }
  const uint16_t frames = woodenFishCardFrames ? woodenFishCardFrames : WOODEN_FISH_SAMPLE_COUNT;
  const int16_t *samples = woodenFishCardAudio ? woodenFishCardAudio : woodenFishStrike;
  if (!audioVolume || birthdayChimeActive || alarmToneActive || musicGenerator ||
      videoAudioActive || xiaozhiAudioOwned()) {
    stopWoodenFishAudio();
    return;
  }
  if (!woodenFishAudioActive) {
    if (!woodenFishSoundRequested) return;
    if (!initializeMusicCodec() || !musicOutput) {
      woodenFishSoundRequested = false;
      return;
    }
    musicOutput->clearOnUnderrun(true);
    if (!musicOutput->SetBuffers(6, 1024) || !musicOutput->SetRate(WOODEN_FISH_SAMPLE_RATE) ||
        !musicOutput->SetChannels(2) || !musicOutput->begin()) {
      woodenFishSoundRequested = false;
      musicOutput->clearOnUnderrun(false);
      musicOutput->SetBuffers(MUSIC_I2S_DMA_BUFFER_COUNT, MUSIC_I2S_DMA_BUFFER_BYTES);
      return;
    }
    woodenFishAudioFrame = woodenFishTailFrame = frames;
    woodenFishAudioActive = true;
    woodenFishLastWriteAt = millis();
    digitalWrite(AUDIO_PA_PIN, HIGH);
  }

  if (woodenFishSoundRequested) {
    woodenFishSoundRequested = false;
    if (woodenFishAudioFrame >= frames && woodenFishTailFrame >= frames) {
      woodenFishLastWriteAt = millis();
    }
    if (woodenFishAudioFrame < frames) {
      woodenFishTailStartFrame = woodenFishTailFrame = woodenFishAudioFrame;
    }
    woodenFishAudioFrame = 0;
    woodenFishAudioEndAt = 0;
  }

  // Smooth sample boundaries, including custom SD sounds that end abruptly.
  auto strikeSample = [&](uint16_t frame) -> int32_t {
    constexpr uint16_t fadeFrames = 48;
    const uint16_t edge = min<uint16_t>(frame, frames - frame - 1);
    return static_cast<int32_t>(samples[frame]) * min(edge, fadeFrames) / fadeFrames;
  };
  // Two voices keep a fresh strike audible while the previous strike decays.
  // Advance only by the samples the non-blocking I2S write accepted.
  int16_t mixed[256];
  for (uint8_t block = 0; block < 6; ++block) {
    const uint16_t first = frames - woodenFishAudioFrame;
    const uint16_t tail = frames - woodenFishTailFrame;
    const uint16_t count = min<uint16_t>(std::size(mixed), max(first, tail));
    if (!count) break;
    for (uint16_t i = 0; i < count; ++i) {
      const int32_t hit = i < first ? strikeSample(woodenFishAudioFrame + i) : 0;
      const int32_t decay = i < tail ? strikeSample(woodenFishTailFrame + i) : 0;
      int32_t sum = hit;
      if (i < tail) {
        const uint16_t elapsed = woodenFishTailFrame + i - woodenFishTailStartFrame;
        sum += decay * (96 - min<uint16_t>(elapsed, 48)) / 96;
      }
      mixed[i] = std::clamp<int32_t>(sum, -32768, 32767);
    }
    const uint16_t written = musicOutput->consumeMonoSamples(mixed, count);
    woodenFishAudioFrame += min(first, written);
    woodenFishTailFrame += min(tail, written);
    if (written) woodenFishLastWriteAt = millis();
    if (written < count) break;
  }

  if (woodenFishAudioFrame < frames || woodenFishTailFrame < frames) {
    if (millis() - woodenFishLastWriteAt >= 300) stopWoodenFishAudio();
    return;
  }
  if (!woodenFishAudioEndAt) {
    // Keep the channel warm through brief gaps between strikes.
    woodenFishAudioEndAt = millis() + 350;
  } else if (static_cast<int32_t>(now - woodenFishAudioEndAt) >= 0) {
    stopWoodenFishAudio();
  }
}

void drawWoodenFish(lv_event_t *event) {
  lv_area_t bounds;
  lv_obj_get_coords(lv_event_get_target(event), &bounds);
  auto *ctx = lv_event_get_draw_ctx(event);
  const uint32_t age = woodenFishAnimating ? millis() - woodenFishTappedAt : 300;
  const int strike = age < 110 ? 8 * (110 - age) / 110 : 0;
  const auto origin = dialOffset({bounds.x1, bounds.y1}, 65, 6 + strike / 2);
  lv_area_t area;
  lv_area_set(&area, origin.x, origin.y, origin.x + WOODEN_FISH_WIDTH - 1,
              origin.y + WOODEN_FISH_HEIGHT - 1);
  lv_draw_img_dsc_t style;
  lv_draw_img_dsc_init(&style);
  style.recolor = lv_color_hex(0xE6B582);
  const auto *image = woodenFishCardImage.data ? &woodenFishCardImage : &woodenFishClassicImage;
  lv_draw_img(ctx, &style, &area, image);
}

void updateWoodenFishCounter() {
  lv_label_set_text_fmt(woodenFishCounter, "%lu", static_cast<unsigned long>(woodenFishCount));
}

void updateWoodenFishSound() {
  setGadgetLabel(woodenFishSoundIcon, woodenFishMuted ? LV_SYMBOL_MUTE : LV_SYMBOL_VOLUME_MAX);
  setGadgetLabel(woodenFishSoundText, woodenFishMuted ? "已静音" : "声音开");
  lv_obj_set_style_text_color(woodenFishSoundIcon, lv_color_hex(
    woodenFishMuted ? 0xC5AB9C : 0xF5BC81), 0);
}

void toggleWoodenFishMute() {
  if (!woodenFishPageVisible || !gadgetPageUsable()) return;
  markUserActivity();
  woodenFishMuted = !woodenFishMuted;
  if (woodenFishMuted) stopWoodenFishAudio();
  updateWoodenFishSound();
}

void woodenFishTap(lv_event_t *) {
  if (!woodenFishPageVisible || !gadgetPageUsable() || gestureStartX < 0 ||
      gestureStartY < 0 || abs(gestureLastX - gestureStartX) > 24 ||
      abs(gestureLastY - gestureStartY) > 24) return;
  if (woodenFishCount < UINT32_MAX) ++woodenFishCount;
  markUserActivity();
  updateWoodenFishCounter();
  woodenFishTappedAt = millis();
  woodenFishAnimUpdatedAt = woodenFishTappedAt;
  woodenFishAnimating = true;
  woodenFishSoundRequested = !woodenFishMuted;
  lv_obj_set_y(woodenFishPulse, 148);
  lv_obj_set_style_text_opa(woodenFishPulse, LV_OPA_COVER, 0);
  lv_obj_clear_flag(woodenFishPulse, LV_OBJ_FLAG_HIDDEN);
  lv_obj_invalidate(woodenFishArt);
}

void showWoodenFishPage() {
  if (woodenFishPageVisible || lowPowerMode) return;
  if (!woodenFishPage) {
    woodenFishPage = createDesktopSurface(lv_scr_act(), 0x171A1E, appPageGestureEvent);
    personalLabel(woodenFishPage, "电子木鱼", 32, 34, 238, 0xFFE3BF);
    personalButton(woodenFishPage, "返回", 342, 22, 105, 0x39312A,
      [](lv_event_t *) { hideWoodenFishPage(true); });

    auto *metric = personalLabel(woodenFishPage, "功德", 0, 95, SCREEN_WIDTH, 0xDBB496);
    woodenFishCounter = personalLabel(woodenFishPage, "0", 0, 123, SCREEN_WIDTH,
      0xFFE3BF, &lv_font_montserrat_48);
    lv_obj_set_style_text_align(metric, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_align(woodenFishCounter, LV_TEXT_ALIGN_CENTER, 0);

    woodenFishArt = lv_obj_create(woodenFishPage);
    lv_obj_remove_style_all(woodenFishArt);
    lv_obj_set_pos(woodenFishArt, 66, 180);
    lv_obj_set_size(woodenFishArt, 350, 182);
    lv_obj_clear_flag(woodenFishArt, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(woodenFishArt, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(woodenFishArt, drawWoodenFish, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_event_cb(woodenFishArt, woodenFishTap, LV_EVENT_SHORT_CLICKED, nullptr);
    woodenFishPulse = personalLabel(woodenFishPage, "+1", 362, 148, 85, 0xF4B36F,
                                    &lv_font_montserrat_28);
    lv_obj_add_flag(woodenFishPulse, LV_OBJ_FLAG_HIDDEN);
    auto *hint = personalLabel(woodenFishPage, "点按敲击  ·  KEY 切换静音", 16, 372, 448, 0xE2C6AA);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

    auto *soundButton = personalButton(woodenFishPage, "", 32, 418, 187, 0x39312A,
      [](lv_event_t *) { toggleWoodenFishMute(); });
    woodenFishSoundIcon = personalLabel(soundButton, "", 17, 0, 32, 0xF5BC81, &lv_font_montserrat_20);
    lv_obj_align(woodenFishSoundIcon, LV_ALIGN_LEFT_MID, 14, 0);
    woodenFishSoundText = personalLabel(soundButton, "", 61, 0, 118, 0xFFE3BF);
    lv_obj_align(woodenFishSoundText, LV_ALIGN_LEFT_MID, 54, 0);
    personalButton(woodenFishPage, "清零", 261, 418, 187, 0x39312A, [](lv_event_t *) {
      woodenFishCount = 0;
      updateWoodenFishCounter();
    });
  }
  loadWoodenFishCardAssets();
  woodenFishPageVisible = true;
  updateWoodenFishCounter();
  updateWoodenFishSound();
  lv_obj_clear_flag(woodenFishPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(woodenFishPage);
}

void hideWoodenFishPage(bool returnToMenu) {
  if (!woodenFishPageVisible) return;
  stopWoodenFishAudio();
  woodenFishPageVisible = false;
  woodenFishAnimating = false;
  lv_obj_add_flag(woodenFishPulse, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(woodenFishPage, LV_OBJ_FLAG_HIDDEN);
  releaseWoodenFishCardAssets();
  if (returnToMenu) showAppMenu(false);
}

void serviceGadgetApps() {
  const uint32_t now = millis();
  if (levelAppWantsAcceleration() && qmiReady && now - levelSampleAt > 450)
    resetLevelReading("保持静止");
  serviceWoodenFishAudio(now);
  if (!woodenFishPageVisible || !woodenFishAnimating || !gadgetPageUsable()) return;
  if (now - woodenFishAnimUpdatedAt < 33) return;
  woodenFishAnimUpdatedAt = now;
  const uint32_t age = now - woodenFishTappedAt;
  if (age >= 320) {
    woodenFishAnimating = false;
    lv_obj_add_flag(woodenFishPulse, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_set_y(woodenFishPulse, 148 - age / 10);
    lv_obj_set_style_text_opa(woodenFishPulse, LV_OPA_COVER - age * LV_OPA_COVER / 320, 0);
  }
  lv_obj_invalidate(woodenFishArt);
}
