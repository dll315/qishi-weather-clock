// The author project's codec, playlist and SD mount also serve its video
// and alarm pages. This layer adds Shengyu's presentation to that player.
void loadMusicLyrics(const String &track) {
  musicLyrics.clear();
  musicLyricsLoaded = false;
  const int extension = track.lastIndexOf('.');
  if (extension < 0) return;
  const String stem = track.substring(0, extension);
  File file = SD.open(stem + ".lrc", FILE_READ);
  if (!file) file = SD.open(stem + ".LRC", FILE_READ);
  if (!file || file.isDirectory() || !file.size() || file.size() > 24576) return;
  std::string text(file.size(), '\0');
  const size_t count = file.read(reinterpret_cast<uint8_t *>(text.data()), text.size());
  if (count == text.size()) musicLyrics = local_music::parseLyrics(text);
  musicLyricsLoaded = !musicLyrics.empty();
}

void paintMusicTide(uint32_t position) {
  for (uint8_t row = 0; row < 3; ++row) {
    if (!musicTideLines[row]) continue;
    lv_obj_invalidate(musicTideLines[row]);
    for (uint8_t i = 0; i < 25; ++i) {
      const float phase = i * 0.30f + position * 0.0023f + row * 0.72f;
      musicTidePoints[row][i] = {
        static_cast<lv_coord_t>(i * 16),
        static_cast<lv_coord_t>(23 + row * 4 + sinf(phase) * (4 + row * 2))
      };
    }
    lv_line_set_points(musicTideLines[row], musicTidePoints[row], 25);
  }
}

void updateMusicLyrics(bool force) {
  if (!musicLyricsPanel || (!musicPageVisible && !force)) return;
  const uint32_t position = musicOutput && musicSource && !videoAudioActive ?
    musicOutput->trackPositionMs() : 0;
  const int active = musicSource && !videoAudioActive ?
    local_music::activeAt(musicLyrics, position) : -1;
  const auto &theme = local_music::Themes[musicTheme];
  if (force || musicActiveCue != active) {
    musicActiveCue = active;
    for (uint8_t row = 0; row < 3; ++row) {
      const int index = active + row - 1;
      const bool exists = index >= 0 && index < static_cast<int>(musicLyrics.size());
      const char *text = exists ? musicLyrics[index].text.c_str() : "";
      if (row == 1 && !exists) {
        text = musicLyricsLoaded ? "等待歌词" :
          (musicTrackCount ? "暂无歌词  ·  放入同名 LRC" : "将音乐放入 TF 卡 /music");
      }
      lv_label_set_text(musicLyricRows[row], text);
    }
    lv_label_set_recolor(musicLyricRows[1], false);
  }
  static int previousWord = -2;
  static int wordCue = -2;
  if (active >= 0) {
    const auto &cue = musicLyrics[active];
    int word = -1;
    for (size_t i = 0; i < cue.words.size(); ++i) {
      if (cue.words[i].at > static_cast<int>(position)) break;
      word = i;
    }
    if (word >= 0 && cue.text.find('#') == std::string::npos &&
        (force || word != previousWord || active != wordCue)) {
      const size_t end = word + 1 < static_cast<int>(cue.words.size()) ?
        cue.words[word + 1].byte : cue.text.size();
      char color[11];
      snprintf(color, sizeof(color), "#%06lX ",
               static_cast<unsigned long>(theme.waveLight));
      const std::string styled = color + cue.text.substr(0, end) + "#" + cue.text.substr(end);
      lv_label_set_recolor(musicLyricRows[1], true);
      lv_label_set_text(musicLyricRows[1], styled.c_str());
    }
    previousWord = word;
    wordCue = active;
  }
  if (force || !musicPaused) {
    static uint32_t lastWavePosition = UINT32_MAX;
    if (force || lastWavePosition == UINT32_MAX ||
        (position != lastWavePosition && (position < lastWavePosition || position - lastWavePosition >= 280))) {
      lastWavePosition = position;
      paintMusicTide(position);
    }
  }
}

void applyMusicTheme() {
  if (!musicLyricsPanel) return;
  const auto &theme = local_music::Themes[musicTheme];
  lv_obj_set_style_bg_color(musicPage, lv_color_hex(theme.base), 0);
  lv_obj_set_style_bg_grad_color(musicPage, lv_color_hex(theme.wash), 0);
  lv_obj_set_style_bg_grad_dir(musicPage, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_bg_color(musicLyricsPanel, lv_color_hex(theme.panel), 0);
  lv_obj_set_style_border_color(musicLyricsPanel, lv_color_hex(theme.tile), 0);
  lv_obj_set_style_text_color(musicTrackLabel, lv_color_hex(theme.current), 0);
  lv_obj_set_style_text_color(musicStatusLabel, lv_color_hex(theme.accent), 0);
  lv_obj_set_style_text_color(musicCountLabel, lv_color_hex(theme.muted), 0);
  lv_obj_set_style_bg_color(musicProgressBar, lv_color_hex(theme.accent), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(lv_obj_get_parent(musicPlayIcon), lv_color_hex(theme.tile), 0);
  if (musicPlaylistPanel) lv_obj_set_style_bg_color(musicPlaylistPanel, lv_color_hex(theme.base), 0);
  lv_label_set_text(musicThemeLabel, theme.name);
  const uint32_t colors[] = {theme.waveLow, theme.waveHigh, theme.waveLight};
  for (uint8_t row = 0; row < 3; ++row) {
    lv_obj_set_style_line_color(musicTideLines[row], lv_color_hex(colors[row]), 0);
    lv_obj_set_style_text_color(musicLyricRows[row],
      lv_color_hex(row == 1 ? theme.current : theme.muted), 0);
  }
  updateMusicLyrics(true);
}

void createMusicLyricsSurface() {
  personalLabel(musicPage, "声屿", 34, 23, 145, 0xFFF1D9);
  lv_obj_t *theme = personalButton(musicPage, "鸢尾", 359, 12, 84, 0x49435A,
    [](lv_event_t *) {
      musicTheme = (musicTheme + 1) % local_music::Themes.size();
      preferences.putUChar("music_theme", musicTheme);
      applyMusicTheme();
    });
  musicThemeLabel = lv_obj_get_child(theme, 0);
  musicLyricsPanel = lv_obj_create(musicPage);
  lv_obj_set_pos(musicLyricsPanel, 29, 117);
  lv_obj_set_size(musicLyricsPanel, 422, 177);
  lv_obj_set_style_radius(musicLyricsPanel, 27, 0);
  lv_obj_set_style_border_width(musicLyricsPanel, 1, 0);
  lv_obj_set_style_pad_all(musicLyricsPanel, 0, 0);
  lv_obj_clear_flag(musicLyricsPanel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(musicLyricsPanel, LV_OBJ_FLAG_GESTURE_BUBBLE);
  for (uint8_t row = 0; row < 3; ++row) {
    musicTideLines[row] = lv_line_create(musicLyricsPanel);
    lv_obj_set_pos(musicTideLines[row], 19, 129);
    lv_obj_set_style_line_width(musicTideLines[row], 2, 0);
    lv_obj_set_style_line_opa(musicTideLines[row], 75 + row * 33, 0);
    lv_obj_clear_flag(musicTideLines[row], LV_OBJ_FLAG_CLICKABLE);
    musicLyricRows[row] = personalLabel(musicLyricsPanel, "", 14, 8 + row * 43,
                                       392, 0xFFF1D9);
    lv_label_set_long_mode(musicLyricRows[row], row == 1 ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(musicLyricRows[row], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_left(musicLyricRows[row], 9, 0);
    lv_obj_set_style_pad_right(musicLyricRows[row], 9, 0);
  }
}

void stopBirthdayChime() {
  if (!birthdayChimeActive) return;
  birthdayChimeActive = false;
  digitalWrite(AUDIO_PA_PIN, LOW);
  if (musicOutput) musicOutput->stop();
}

bool startBirthdayChime(bool giftMelody) {
  if (birthdayChimeActive || alarmAlertVisible || musicGenerator || xiaozhiAudioOwned() ||
      weatherPageVisible || lowPowerMode) return false;
  stopWoodenFishAudio();
  if (!initializeMusicCodec() || !musicOutput) return false;
  if (!musicOutput->SetRate(22050) || !musicOutput->SetChannels(2) ||
      !musicOutput->begin()) return false;
  birthdayChimeOffset = 0;
  birthdayGiftMelody = giftMelody;
  birthdayChimeDrainAt = 0;
  birthdayChimeActive = true;
  digitalWrite(AUDIO_PA_PIN, HIGH);
  return true;
}

void serviceBirthdayChime() {
  if (!birthdayChimeActive || !musicOutput) return;
  constexpr uint32_t noteUnit = 3500;
  constexpr uint16_t frequencies[] = {262, 294, 330, 349, 392, 440, 466, 523};
  constexpr uint8_t notes[] = {0,0,1,0,3,2, 0,0,1,0,4,3, 0,0,7,5,3,2,1, 6,6,5,3,4,3};
  constexpr uint8_t durations[] = {1,1,2,2,2,4, 1,1,2,2,2,4, 1,1,2,2,2,2,4, 1,1,2,2,2,5};
  uint32_t melodyUnits = 0;
  for (const auto duration : durations) melodyUnits += duration;
  const uint32_t length = birthdayGiftMelody ? melodyUnits * noteUnit : std::size(birthdayChimeSamples);
  int16_t rendered[256];
  for (uint8_t block = 0; block < 4 && birthdayChimeOffset < length; ++block) {
    const uint16_t planned = min<uint32_t>(256, length - birthdayChimeOffset);
    const int16_t *samples = rendered;
    if (birthdayGiftMelody) {
      size_t note = 0;
      uint32_t age = birthdayChimeOffset;
      while (note + 1 < std::size(notes) && age >= durations[note] * noteUnit)
        age -= durations[note++] * noteUnit;
      for (uint16_t i = 0; i < planned; ++i, ++age) {
        if (note + 1 < std::size(notes) && age >= durations[note] * noteUnit) {
          ++note;
          age = 0;
        }
        const uint32_t noteLength = durations[note] * noteUnit;
        const uint32_t remaining = noteLength > age + 350 ? noteLength - age - 350 : 0;
        const uint32_t envelope = min<uint32_t>(min<uint32_t>(age * 3, remaining), 2000);
        const int32_t phase = ((age * frequencies[notes[note]]) % 22050) / 43;
        const int32_t triangle = phase < 256 ? phase - 128 : 383 - phase;
        rendered[i] = triangle * static_cast<int32_t>(envelope) / 42;
      }
    } else {
      samples = birthdayChimeSamples + birthdayChimeOffset;
    }
    const uint16_t written = musicOutput->consumeMonoSamples(samples, planned);
    birthdayChimeOffset += written;
    if (written < planned) break;
  }
  if (birthdayChimeOffset < length) return;
  if (!birthdayChimeDrainAt) {
    birthdayChimeDrainAt = millis() + musicOutput->dmaCapacityFrames() * 1000UL / 22050 + 15;
  } else if (static_cast<int32_t>(millis() - birthdayChimeDrainAt) >= 0) {
    stopBirthdayChime();
  }
}
