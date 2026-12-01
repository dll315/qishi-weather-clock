#include "src/personal/birthday_gift_art.h"

enum class GiftScene : uint8_t { Cake, Blessing, Flowers, Count };
constexpr uint8_t GIFT_SCENE_COUNT = static_cast<uint8_t>(GiftScene::Count);
constexpr uint32_t GIFT_OPEN_MS = 900;
lv_obj_t *giftPage = nullptr;
lv_obj_t *giftIntro = nullptr;
lv_obj_t *giftHeading = nullptr;
lv_obj_t *giftNavigation = nullptr;
lv_obj_t *giftLid = nullptr;
lv_obj_t *giftBase = nullptr;
lv_obj_t *giftArt = nullptr;
lv_obj_t *giftSoundIcon = nullptr;
lv_obj_t *giftScenes[GIFT_SCENE_COUNT] = {};
lv_obj_t *giftDots[GIFT_SCENE_COUNT] = {};
lv_obj_t *giftIntroLabels[3] = {};
lv_obj_t *giftBlessingLines[4] = {};
GiftScene giftScene = GiftScene::Cake;
bool giftOpened = false;
bool giftOpening = false;
bool giftMuted = false;
bool giftChimeOwned = false;
uint32_t giftOpeningAt = 0;
uint32_t giftSceneAt = 0;
uint32_t giftLastFrame = 0;
uint32_t giftNextChime = 0;

lv_point_t giftOrigin(lv_event_t *event) {
  lv_area_t coords;
  lv_obj_get_coords(lv_event_get_target(event), &coords);
  return {coords.x1, coords.y1};
}

void giftLight(lv_draw_ctx_t *ctx, lv_point_t p, int rx, int ry, uint32_t color, lv_opa_t opacity) {
  lv_draw_rect_dsc_t dsc;
  lv_draw_rect_dsc_init(&dsc);
  dsc.bg_color = lv_color_hex(color);
  dsc.bg_opa = opacity;
  dsc.radius = LV_RADIUS_CIRCLE;
  lv_area_t area;
  lv_area_set(&area, p.x - rx, p.y - ry, p.x + rx, p.y + ry);
  lv_draw_rect(ctx, &dsc, &area);
}

void drawGiftSky(lv_event_t *event) {
  auto *ctx = lv_event_get_draw_ctx(event);
  const auto origin = giftOrigin(event);
  uint32_t seed = 0xB21BB115;
  for (int i = 0; i < 58; ++i) {
    seed = seed * 1664525U + 1013904223U;
    const int x = (seed >> 12) % SCREEN_WIDTH;
    seed = seed * 1664525U + 1013904223U;
    const int y = i < 39 ? (seed >> 12) % SCREEN_HEIGHT : 388 - x * 67 / 100 + int((seed >> 12) % 67) - 34;
    const auto p = dialOffset(origin, x, y);
    if (p.x < ctx->clip_area->x1 || p.x > ctx->clip_area->x2 || p.y < ctx->clip_area->y1 || p.y > ctx->clip_area->y2) continue;
    giftLight(ctx, p, i % 16 == 0 ? 1 : 0, i % 16 == 0 ? 1 : 0, i % 5 ? 0xCECFFB : 0xFFDBCF,
              65 + (seed >> 22) % 137);
  }
  for (auto star : {dialOffset(origin, 72, 110), dialOffset(origin, 404, 96),
                    dialOffset(origin, 426, 296), dialOffset(origin, 133, 399)}) {
    drawDialLine(ctx, dialOffset(star, -8, 0), dialOffset(star, 8, 0), 0x676887, 1);
    drawDialLine(ctx, dialOffset(star, 0, -9), dialOffset(star, 0, 9), 0x676887, 1);
    giftLight(ctx, star, 1, 1, 0xFFF2F7, LV_OPA_COVER);
  }
}

void drawGiftIntroRings(lv_event_t *event) {
  if (giftOpening) return;
  const auto center = dialOffset(giftOrigin(event), 240, 234);
  auto *ctx = lv_event_get_draw_ctx(event);
  drawDialArc(ctx, center, 150, 0, 360, 0x3F3456, 1);
  drawDialArc(ctx, center, 138, 0, 360, 0x302E51, 1);
}

void drawGiftPhoto(lv_draw_ctx_t *ctx, const lv_img_dsc_t &image, lv_point_t topLeft, lv_opa_t opacity) {
  lv_draw_img_dsc_t draw;
  lv_draw_img_dsc_init(&draw);
  draw.opa = opacity;
  lv_area_t area;
  lv_area_set(&area, topLeft.x, topLeft.y, topLeft.x + image.header.w - 1,
              topLeft.y + image.header.h - 1);
  lv_draw_img(ctx, &draw, &area, &image);
}

void drawGiftCake(lv_draw_ctx_t *ctx, lv_point_t origin, uint32_t age) {
  const uint32_t rise = min<uint32_t>(age, 540);
  const int top = 4 + (540 - rise) * 14 / 540;
  const auto center = dialOffset(origin, 173, 117 + top);
  giftLight(ctx, center, 134, 101, 0xF6A4A7, 12);
  drawGiftPhoto(ctx, giftCakeImage, dialOffset(origin, 173 - giftCakeImage.header.w / 2, top),
                130 + rise * 125 / 540);
}

void drawGiftFlowers(lv_draw_ctx_t *ctx, lv_point_t origin, uint32_t age) {
  const float phase = (age % 5200) * 0.0012083f;
  const int drift = lroundf(sinf(phase) * 4);
  const int lift = lroundf(cosf(phase) * 3);
  const auto center = dialOffset(origin, 173 + drift, 111 + lift);
  giftLight(ctx, center, 132, 105, 0xF3ACCC, 12);
  drawGiftPhoto(ctx, giftFlowersImage,
                dialOffset(origin, 173 - giftFlowersImage.header.w / 2 + drift, 10 + lift), LV_OPA_COVER);
  for (int i = 0; i < 9; ++i) {
    const int y = (age / 19 + 41 * i) % 263;
    const int x = (i * 117 + y / 4) % 336;
    giftLight(ctx, dialOffset(origin, x, y), 2, 1, 0xFFC9DD, 100 + i * 12);
  }
}

void drawGiftArt(lv_event_t *event) {
  if (!giftOpened && !giftOpening) return;
  const auto origin = giftOrigin(event);
  auto *ctx = lv_event_get_draw_ctx(event);
  const uint32_t age = millis() - giftSceneAt;
  if (giftOpening) {
    const uint32_t openingAge = millis() - giftOpeningAt;
    const auto center = dialOffset(origin, 173, 143);
    giftLight(ctx, center, 71, 39, 0xFFCBAB, 76);
    for (int i = 0; i < 26; ++i) {
      const auto point = dialPoint(dialOffset(center, 0, openingAge / 22), i / 26.0f,
                                   openingAge * (21 + i % 5) / 130);
      giftLight(ctx, point, i % 3 ? 1 : 2, 1, i % 2 ? 0xFDC6D9 : 0xFFE4B0, (GIFT_OPEN_MS - min(openingAge, GIFT_OPEN_MS)) / 4);
    }
  } else if (giftScene == GiftScene::Cake) {
    drawGiftCake(ctx, origin, age);
  } else if (giftScene == GiftScene::Flowers) {
    drawGiftFlowers(ctx, origin, age);
  }
}

lv_obj_t *giftText(lv_obj_t *parent, const char *text, int y, uint32_t color,
                   const lv_font_t *font = &music_song_26, int spacing = 2) {
  auto *label = personalLabel(parent, text, 28, y, 424, color, font);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_letter_space(label, spacing, 0);
  return label;
}

void updateGiftSoundIcon() {
  lv_label_set_text(giftSoundIcon, giftMuted ? LV_SYMBOL_MUTE : LV_SYMBOL_AUDIO);
}

void stopGiftChime() {
  if (giftChimeOwned && birthdayChimeActive) stopBirthdayChime();
  giftChimeOwned = false;
}

void selectGiftScene(uint8_t index) {
  giftScene = static_cast<GiftScene>(index % GIFT_SCENE_COUNT);
  giftSceneAt = millis();
  for (uint8_t i = 0; i < GIFT_SCENE_COUNT; ++i) {
    const bool selected = i == static_cast<uint8_t>(giftScene);
    if (selected) lv_obj_clear_flag(giftScenes[i], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(giftScenes[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(giftDots[i], selected ? 17 : 6);
    lv_obj_set_style_bg_color(giftDots[i], lv_color_hex(selected ? 0xFFB1CD : 0x5D5876), 0);
  }
  if (giftScene == GiftScene::Blessing) {
    for (auto *label : giftBlessingLines) lv_obj_set_style_text_opa(label, LV_OPA_TRANSP, 0);
  }
  lv_obj_invalidate(giftArt);
}

void giftGesture(lv_event_t *event) {
  if (!gadgetPageUsable()) return;
  auto *input = lv_indev_get_act();
  if (!input) return;
  const lv_dir_t direction = logicalGestureDirection(input);
  if (direction != LV_DIR_LEFT && direction != LV_DIR_RIGHT) {
    appPageGestureEvent(event);
    return;
  }
  if (!giftOpened || giftOpening) return;
  lv_indev_wait_release(input);
  markUserActivity();
  selectGiftScene(static_cast<uint8_t>(giftScene) + (direction == LV_DIR_LEFT ? 1 : GIFT_SCENE_COUNT - 1));
}

void giftOpen(lv_event_t *) {
  if (giftOpened || giftOpening || !birthdayGiftPageVisible || !gadgetPageUsable()) return;
  giftOpening = true;
  giftOpeningAt = millis();
  giftNextChime = giftOpeningAt + GIFT_OPEN_MS + 300;
  markUserActivity();
  for (auto *label : giftIntroLabels) lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
}

void createBirthdayGift() {
  giftPage = createDesktopSurface(lv_scr_act(), 0x1A2246, giftGesture);
  lv_obj_set_style_bg_grad_color(giftPage, lv_color_hex(0x070914), 0);
  lv_obj_set_style_bg_grad_dir(giftPage, LV_GRAD_DIR_VER, 0);
  lv_obj_add_event_cb(giftPage, drawGiftSky, LV_EVENT_DRAW_MAIN, nullptr);

  giftArt = lv_obj_create(giftPage);
  lv_obj_remove_style_all(giftArt);
  lv_obj_set_pos(giftArt, 67, 83);
  lv_obj_set_size(giftArt, 346, 267);
  lv_obj_clear_flag(giftArt, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(giftArt, drawGiftArt, LV_EVENT_DRAW_MAIN, nullptr);

  for (auto &scene : giftScenes) {
    scene = lv_obj_create(giftPage);
    lv_obj_remove_style_all(scene);
    lv_obj_set_size(scene, SCREEN_WIDTH, SCREEN_HEIGHT);
    lv_obj_clear_flag(scene, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(scene, LV_OBJ_FLAG_HIDDEN);
  }
  giftText(giftScenes[0], "许个愿吧", 345, 0xFFE6EF);
  giftText(giftScenes[0], "烛光会替你保密", 377, 0xCDC1E6);
  giftText(giftScenes[1], "FOR YOU", 108, 0xC4B2DC, &lv_font_montserrat_18, 6);
  giftBlessingLines[0] = giftText(giftScenes[1], "愿你所念皆如愿", 165, 0xFFF0F6, &music_song_26, 6);
  giftBlessingLines[1] = giftText(giftScenes[1], "所行皆坦途", 217, 0xFFF0F6, &music_song_26, 6);
  giftBlessingLines[2] = giftText(giftScenes[1], "所遇皆温柔", 269, 0xFFF0F6, &music_song_26, 6);
  giftBlessingLines[3] = giftText(giftScenes[1], "— 生日快乐 —", 333, 0xC9B8DF);
  giftText(giftScenes[2], "花与春天", 345, 0xFFE6EF);
  giftText(giftScenes[2], "都给你", 377, 0xCDC1E6);

  giftHeading = personalLabel(giftPage, "HAPPY BIRTHDAY", 75, 56, 185, 0xCDC0E8, &lv_font_montserrat_14);
  lv_obj_set_style_text_letter_space(giftHeading, 2, 0);
  lv_obj_add_flag(giftHeading, LV_OBJ_FLAG_HIDDEN);
  giftNavigation = lv_obj_create(giftPage);
  lv_obj_remove_style_all(giftNavigation);
  lv_obj_set_pos(giftNavigation, 0, 407);
  lv_obj_set_size(giftNavigation, SCREEN_WIDTH, 64);
  lv_obj_clear_flag(giftNavigation, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(giftNavigation, LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_GESTURE_BUBBLE);
  for (uint8_t i = 0; i < GIFT_SCENE_COUNT; ++i) {
    auto *target = lv_obj_create(giftNavigation);
    lv_obj_remove_style_all(target);
    lv_obj_set_pos(target, 201 + 26 * i, 28);
    lv_obj_set_size(target, 26, 31);
    lv_obj_clear_flag(target, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(target, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(target, [](lv_event_t *event) {
      if (giftOpened && !giftOpening && gadgetPageUsable()) {
        markUserActivity();
        selectGiftScene(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
      }
    }, LV_EVENT_SHORT_CLICKED, reinterpret_cast<void *>(i));
    giftDots[i] = lv_obj_create(target);
    lv_obj_remove_style_all(giftDots[i]);
    lv_obj_set_size(giftDots[i], 6, 6);
    lv_obj_set_style_radius(giftDots[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(giftDots[i], LV_OPA_COVER, 0);
    lv_obj_clear_flag(giftDots[i], LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(giftDots[i]);
  }

  giftIntro = lv_obj_create(giftPage);
  lv_obj_remove_style_all(giftIntro);
  lv_obj_set_size(giftIntro, SCREEN_WIDTH, SCREEN_HEIGHT);
  lv_obj_clear_flag(giftIntro, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(giftIntro, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(giftIntro, drawGiftIntroRings, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(giftIntro, giftOpen, LV_EVENT_SHORT_CLICKED, nullptr);
  giftIntroLabels[0] = personalLabel(giftIntro, "A GIFT FOR YOU", 75, 56, 192, 0xD4C1E7, &lv_font_montserrat_16);
  lv_obj_set_style_text_letter_space(giftIntroLabels[0], 3, 0);
  giftIntroLabels[1] = giftText(giftIntro, "轻触礼盒 · 打开惊喜", 370, 0xFBE3EC);
  giftIntroLabels[2] = giftText(giftIntro, "TAP TO OPEN", 405, 0xA99ABC, &lv_font_montserrat_16, 5);
  giftBase = lv_img_create(giftIntro);
  lv_img_set_src(giftBase, &giftBaseImage);
  lv_obj_set_pos(giftBase, 113, 204);
  giftLid = lv_img_create(giftIntro);
  lv_img_set_src(giftLid, &giftLidImage);
  lv_obj_set_pos(giftLid, 113, 110);
  lv_obj_clear_flag(giftBase, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(giftLid, LV_OBJ_FLAG_CLICKABLE);

  auto *sound = personalButton(giftPage, "", 277, 40, 52, 0x303452, [](lv_event_t *) {
    if (!gadgetPageUsable()) return;
    giftMuted = !giftMuted;
    if (giftMuted) stopGiftChime();
    else giftNextChime = millis();
    updateGiftSoundIcon();
  });
  giftSoundIcon = lv_obj_get_child(sound, 0);
  lv_obj_set_style_text_font(giftSoundIcon, &lv_font_montserrat_20, 0);
  updateGiftSoundIcon();
  personalButton(giftPage, "返回", 336, 40, 81, 0x303452,
    [](lv_event_t *) { markUserActivity(); hideBirthdayGiftPage(true); });
}

void showBirthdayGiftPage() {
  if (birthdayGiftPageVisible || lowPowerMode) return;
  if (!giftPage) createBirthdayGift();
  birthdayGiftPageVisible = true;
  giftSceneAt = millis();
  giftNextChime = giftSceneAt + 350;
  lv_obj_clear_flag(giftPage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(giftPage);
}

void hideBirthdayGiftPage(bool returnToMenu) {
  if (!birthdayGiftPageVisible) return;
  birthdayGiftPageVisible = false;
  stopGiftChime();
  lv_obj_add_flag(giftPage, LV_OBJ_FLAG_HIDDEN);
  if (returnToMenu && !lowPowerMode) showAppMenu(false);
}

void serviceBirthdayGift() {
  if (!birthdayGiftPageVisible || !gadgetPageUsable()) {
    stopGiftChime();
    return;
  }
  const uint32_t now = millis();
  if (!birthdayChimeActive) giftChimeOwned = false;
  if (giftOpened && !giftOpening && !giftMuted && audioVolume && giftNextChime &&
      static_cast<int32_t>(now - giftNextChime) >= 0) {
    giftChimeOwned = startBirthdayChime(true) || giftChimeOwned;
    giftNextChime = giftChimeOwned ? 0 : now + 1000;
  }
  if (now - giftLastFrame < 100) return;
  const uint32_t previousFrame = giftLastFrame;
  giftLastFrame = now;
  if (giftOpening) {
    const uint32_t age = now - giftOpeningAt;
    if (age >= GIFT_OPEN_MS) {
      giftOpened = true;
      giftOpening = false;
      lv_obj_add_flag(giftIntro, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(giftHeading, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(giftNavigation, LV_OBJ_FLAG_HIDDEN);
      selectGiftScene(0);
    } else {
      lv_obj_set_pos(giftLid, 113 - age / 54, 110 - age / 9);
      lv_obj_set_style_img_opa(giftLid, 255 - age * 255 / GIFT_OPEN_MS, 0);
      if (age > 410) lv_obj_set_style_img_opa(giftBase, (GIFT_OPEN_MS - age) * 255 / 490, 0);
    }
  } else if (!giftOpened) {
    return;
  } else if (giftScene == GiftScene::Blessing) {
    const int32_t age = now - giftSceneAt;
    for (int i = 0; i < 4; ++i) {
      const auto opacity = constrain((min<int32_t>(age, 1600) - i * 210) * 255 / 530, 0, 255);
      if (lv_obj_get_style_text_opa(giftBlessingLines[i], 0) != opacity)
        lv_obj_set_style_text_opa(giftBlessingLines[i], opacity, 0);
    }
    return;
  }
  // Redraw the completed cake once and then leave it static.
  if (giftScene == GiftScene::Cake && !giftOpening &&
      static_cast<int32_t>(previousFrame - giftSceneAt) >= 540) return;
  lv_obj_invalidate(giftArt);
}
