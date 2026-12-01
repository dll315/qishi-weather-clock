// Daily quote API requests run off the LVGL loop. All UI and NVS writes stay
// in the main task, including delivery of a cached quote after a restart.
constexpr size_t DAILY_RESPONSE_LIMIT = 4096;
constexpr uint32_t DAILY_RETRY_MS = 5UL * 60UL * 1000UL;
constexpr lv_coord_t QUOTE_TEXT_WIDTH = 350;
constexpr lv_coord_t QUOTE_VIEW_HEIGHT = 214;
constexpr lv_coord_t QUOTE_AUTHOR_GAP = 16;

// The shared font contains the full GB2312 set. Scale every glyph from that
// same source so a quote never mixes two typefaces or optical sizes.
constexpr int QUOTE_GLYPH_LIMIT = 48;
constexpr int quoteScale(int value) {
  return (value * 7 + (value < 0 ? -2 : 2)) / 5;
}

uint8_t sharpenQuoteAlpha(int coverage) {
  // Tighten the antialiased edge and fill thin strokes lost when enlarging
  // the two-bit source. The intermediate alpha values still smooth diagonals.
  return static_cast<uint8_t>(std::clamp((coverage * 3 - 128) / 2 + 12, 0, 255));
}

bool largeQuoteGlyph(const lv_font_t *, lv_font_glyph_dsc_t *glyph,
                     uint32_t letter, uint32_t next) {
  if (!music_song_26.get_glyph_dsc(&music_song_26, glyph, letter, next)) return false;
  glyph->adv_w = quoteScale(glyph->adv_w);
  glyph->box_w = quoteScale(glyph->box_w);
  glyph->box_h = quoteScale(glyph->box_h);
  glyph->ofs_x = quoteScale(glyph->ofs_x);
  glyph->ofs_y = quoteScale(glyph->ofs_y);
  glyph->bpp = 8;
  return glyph->box_w <= QUOTE_GLYPH_LIMIT && glyph->box_h <= QUOTE_GLYPH_LIMIT;
}

const uint8_t *largeQuoteBitmap(const lv_font_t *, uint32_t letter) {
  lv_font_glyph_dsc_t source{};
  if (!music_song_26.get_glyph_dsc(&music_song_26, &source, letter, 0) ||
      !source.box_w || !source.box_h || source.bpp != 2) return nullptr;
  const int width = quoteScale(source.box_w), height = quoteScale(source.box_h);
  if (width > QUOTE_GLYPH_LIMIT || height > QUOTE_GLYPH_LIMIT) return nullptr;
  const uint8_t *packed = music_song_26.get_glyph_bitmap(&music_song_26, letter);
  if (!packed) return nullptr;

  static uint8_t alpha[QUOTE_GLYPH_LIMIT * QUOTE_GLYPH_LIMIT];
  const auto pixel = [&](int x, int y) -> int {
    const int index = y * source.box_w + x;
    return ((packed[index / 4] >> (6 - 2 * (index % 4))) & 3) * 85;
  };
  for (int y = 0; y < height; ++y) {
    const int sy = height > 1 ? y * (source.box_h - 1) * 16 / (height - 1) : 0;
    const int y0 = sy / 16, y1 = std::min<int>(y0 + 1, source.box_h - 1), fy = sy % 16;
    for (int x = 0; x < width; ++x) {
      const int sx = width > 1 ? x * (source.box_w - 1) * 16 / (width - 1) : 0;
      const int x0 = sx / 16, x1 = std::min<int>(x0 + 1, source.box_w - 1), fx = sx % 16;
      const int top = pixel(x0, y0) * (16 - fx) + pixel(x1, y0) * fx;
      const int bottom = pixel(x0, y1) * (16 - fx) + pixel(x1, y1) * fx;
      alpha[y * width + x] = sharpenQuoteAlpha((top * (16 - fy) + bottom * fy + 128) / 256);
    }
  }
  return alpha;
}

const lv_font_t largeQuoteFont = {
  .get_glyph_dsc = largeQuoteGlyph,
  .get_glyph_bitmap = largeQuoteBitmap,
  .line_height = 42,
  .base_line = 10,
};
constexpr const char *DAILY_LOCAL_QUOTES[] = {
  "给今天留一段空白，写下你最想记住的事。",
  "路上的风景，不必等到抵达才算数。",
  "今天听到的歌，也许会替你记住此刻。",
  "天色慢慢暗下来，窗里也可以有一小片晴天。",
  "先做一件小事，给今天一个温柔的开头。",
  "记得抬头看看，光每天落在不一样的地方。",
  "把喜欢的事留一点给明天，也把现在的快乐留给自己。"
};
constexpr uint8_t DAILY_LOCAL_COUNT = sizeof(DAILY_LOCAL_QUOTES) / sizeof(DAILY_LOCAL_QUOTES[0]);
extern const uint8_t quoteCaStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t quoteCaEnd[] asm("_binary_x509_crt_bundle_end");

struct QuoteConfig {
  char url[289] = "https://v1.jinrishici.com/rensheng/lizhi";
  char textField[65] = "content";
  char authorField[65] = "author";
  char token[161] = {};
};

uint32_t quoteConfigFingerprint(const QuoteConfig &config) {
  uint32_t hash = 2166136261UL;
  for (const char *field : {config.url, config.textField, config.authorField, config.token}) {
    while (*field) hash = (hash ^ static_cast<uint8_t>(*field++)) * 16777619UL;
    hash *= 16777619UL;
  }
  return hash;
}

struct QuoteRequest {
  QuoteConfig config;
  uint32_t revision = 0;
  int date = 0;
};

struct QuoteResult {
  uint32_t revision = 0;
  uint32_t configFingerprint = 0;
  int date = 0;
  int status = 0;
  char text[361] = {};
  char author[103] = {};
};

QuoteConfig quoteConfig;
QuoteResult quoteCache;
QueueHandle_t quoteResponses = nullptr;
bool quoteBusy = false;
bool quoteManualRequest = false;
bool quoteShowingLocal = false;
uint32_t quoteRevision = 1;
uint32_t quoteNextAttempt = 0;
int quoteResultStatus = 0;
int quoteShownDay = -1;
uint8_t quoteLocalIndex = 0;
lv_obj_t *quotePage = nullptr;
lv_obj_t *quoteDateLabel = nullptr;
lv_obj_t *quoteTextLabel = nullptr;
lv_obj_t *quoteAuthorLabel = nullptr;
lv_obj_t *quoteScroll = nullptr;

class QuoteResponseStream : public Stream {
 public:
  String body;
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  size_t write(uint8_t byte) override { return write(&byte, 1); }
  size_t write(const uint8_t *bytes, size_t length) override {
    if (length > DAILY_RESPONSE_LIMIT - body.length()) return 0;
    return body.concat(reinterpret_cast<const char *>(bytes), length) ? length : 0;
  }
};

String quoteStringAt(cJSON *node, const char *field) {
  String path(field);
  while (!path.isEmpty() && node) {
    const int separator = path.indexOf('.');
    const String key = separator < 0 ? path : path.substring(0, separator);
    if (cJSON_IsArray(node)) {
      const int index = key.length() <= 4 ? birthday::number(
        std::string_view(key.c_str(), key.length())) : -1;
      node = key.isEmpty() || index < 0 ? nullptr : cJSON_GetArrayItem(node, index);
    } else {
      node = cJSON_GetObjectItemCaseSensitive(node, key.c_str());
    }
    path = separator < 0 ? String() : path.substring(separator + 1);
  }
  return cJSON_IsString(node) ? String(node->valuestring) : String();
}

void copyQuoteText(char *output, size_t capacity, const String &input) {
  size_t length = min(capacity - 1, static_cast<size_t>(input.length()));
  // Truncation must leave a complete UTF-8 character at the label boundary.
  while (length && length < input.length() &&
         (static_cast<uint8_t>(input[length]) & 0xC0) == 0x80) --length;
  memcpy(output, input.c_str(), length);
  output[length] = '\0';
}

void decodeQuote(const QuoteConfig &config, String body, QuoteResult &result) {
  body.trim();
  if (body.isEmpty()) { result.status = -110; return; }
  std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(
    cJSON_ParseWithOpts(body.c_str(), nullptr, true), cJSON_Delete);
  String quote;
  if (json) {
    quote = quoteStringAt(json.get(), config.textField);
    if (quote.isEmpty() && !config.textField[0]) {
      for (const char *key : {"hitokoto", "quote", "content", "text", "data.content", "0.q"}) {
        quote = quoteStringAt(json.get(), key);
        if (!quote.isEmpty()) break;
      }
    }
    String author = quoteStringAt(json.get(), config.authorField);
    if (author.isEmpty() && !config.authorField[0]) {
      for (const char *key : {"from_who", "author", "from", "data.author", "0.a"}) {
        author = quoteStringAt(json.get(), key);
        if (!author.isEmpty()) break;
      }
    }
    author.trim();
    copyQuoteText(result.author, sizeof(result.author), author);
  } else if (!config.textField[0] && body[0] != '{' && body[0] != '[' &&
             body[0] != '<' && body[0] != '"') {
    quote = body;
  }
  quote.trim();
  copyQuoteText(result.text, sizeof(result.text), quote);
  if (!result.text[0]) result.status = -110;
}

void fetchDailyQuote(void *parameter) {
  {
    std::unique_ptr<QuoteRequest> request(static_cast<QuoteRequest *>(parameter));
    const auto &config = request->config;
    QuoteResult result;
    result.revision = request->revision;
    result.configFingerprint = quoteConfigFingerprint(request->config);
    result.date = request->date;
    WiFiClient tcp;
    WiFiClientSecure tls;
    HTTPClient http;
    const String url(config.url);
    const bool secure = url.startsWith("https://");
    if (secure) {
      tls.setHandshakeTimeout(5);
      tls.setCACertBundle(quoteCaStart, quoteCaEnd - quoteCaStart);
    }
    http.setConnectTimeout(4500);
    http.setTimeout(4500);
    http.setReuse(false);
    auto &client = secure ? static_cast<NetworkClient &>(tls) : tcp;
    if (!http.begin(client, url)) {
      result.status = -111;
    } else {
      http.addHeader("Accept", "application/json, text/plain");
      if (config.token[0]) {
        http.addHeader("Authorization", String("Bearer ") + config.token);
      }
      result.status = http.GET();
      if (result.status == HTTP_CODE_OK) {
        QuoteResponseStream response;
        if (http.getSize() > static_cast<int>(DAILY_RESPONSE_LIMIT) ||
            http.writeToStream(&response) < 0) {
          result.status = -112;
        } else {
          decodeQuote(config, std::move(response.body), result);
        }
      }
      http.end();
    }
    xQueueSend(quoteResponses, &result, 0);
  }
  vTaskDelete(nullptr);
}

String personalGlyphs(const lv_font_t *font, const char *text) {
  String display;
  display.reserve(strlen(text));
  uint32_t offset = 0;
  bool missing = false;
  while (text[offset]) {
    const uint32_t start = offset;
    const uint32_t letter = _lv_txt_encoded_next(text, &offset);
    if (letter == '\r' && text[offset] == '\n') continue;
    if (letter == '\n' || letter == '\r') {
      display += '\n';
      missing = false;
    } else if (letter == '\t' || letter == 0xa0) {
      display += ' ';
      missing = false;
    } else if (letter >= 0x20 && letter != 0x7f &&
               letter != 0x200d && letter != 0xfe0e && letter != 0xfe0f) {
      lv_font_glyph_dsc_t glyph;
      if (lv_font_get_glyph_dsc(font, &glyph, letter, 0) && !glyph.is_placeholder) {
        display.concat(text + start, offset - start);
        missing = false;
      } else if (!missing) {
        display += "…";
        missing = true;
      }
    }
  }
  return display;
}

void setPersonalText(lv_obj_t *label, const char *text) {
  const auto *font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
  lv_label_set_text(label, personalGlyphs(font, text).c_str());
}

uint32_t quoteLineBreak(const char *text, uint32_t length, const lv_font_t *font,
                        lv_coord_t spacing) {
  const auto textWidth = lv_txt_get_width(text, length, font, spacing, LV_TEXT_FLAG_NONE);
  if (textWidth <= QUOTE_TEXT_WIDTH) return length;
  const bool balance = textWidth < 2 * QUOTE_TEXT_WIDTH;
  const int target = balance ? textWidth / 2 : QUOTE_TEXT_WIDTH;
  const auto wordLetter = [](uint32_t c) { return (c < 128 && isalnum(c)) || (c >= 0xC0 && c <= 0x24F); };
  constexpr std::u32string_view opening = U"([{（［｛《〈「『【〔〖“‘";
  constexpr std::u32string_view closing = U")]},.;:!?%）］｝》〉」』】〕〗，。；：！？、’”％…";
  constexpr std::u32string_view pauses = U",.!?;，。！？；、";
  constexpr std::u32string_view sentenceEnds = U"。！？";
  uint32_t best = 0, sentenceEnd = 0, safeBreak = 0, forcedBreak = 0;
  int bestCost = QUOTE_TEXT_WIDTH + 1;
  int width = -spacing;
  uint32_t offset = 0;
  uint32_t current = _lv_txt_encoded_next(text, &offset);
  while (offset < length) {
    uint32_t nextOffset = offset;
    const auto next = _lv_txt_encoded_next(text, &nextOffset);
    width += lv_font_get_glyph_width(font, current, next) + spacing;
    if (width > QUOTE_TEXT_WIDTH) break;
    forcedBreak = offset;
    if (current != ' ' && opening.find(current) == opening.npos &&
        closing.find(next) == closing.npos && !(wordLetter(current) && wordLetter(next))) {
      safeBreak = offset;
      if (width >= target * 2 / 3 && sentenceEnds.find(current) != sentenceEnds.npos) {
        sentenceEnd = offset;
      }
      if (!balance || textWidth - width - spacing <= QUOTE_TEXT_WIDTH) {
        // For two short Chinese lines, a clause boundary reads well when both lines retain enough text.
        const bool nearCenter = width >= target * 2 / 3 && width <= target * 4 / 3;
        const int pauseBonus = pauses.find(current) == pauses.npos ? 0 :
          balance && nearCenter && current >= 0x80 ? QUOTE_TEXT_WIDTH : 24;
        const int cost = std::abs(target - width) - pauseBonus;
        if (cost <= bestCost) {
          best = offset;
          bestCost = cost;
        }
      }
    }
    current = next;
    offset = nextOffset;
  }
  if (sentenceEnd) return sentenceEnd;
  return best ? best : (safeBreak ? safeBreak : forcedBreak);
}

lv_coord_t setQuoteText(lv_obj_t *label, const char *text) {
  const auto *font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
  const auto spacing = lv_obj_get_style_text_letter_space(label, LV_PART_MAIN);
  const auto lineSpacing = lv_obj_get_style_text_line_space(label, LV_PART_MAIN);
  const String sanitized = personalGlyphs(font, text);
  String display;
  display.reserve(sanitized.length() + 16);
  const char *line = sanitized.c_str();
  while (*line) {
    if (*line == ' ') { ++line; continue; }
    const char *newline = strchr(line, '\n');
    const uint32_t length = newline ? newline - line : strlen(line);
    uint32_t count = quoteLineBreak(line, length, font, spacing);
    if (!count && length) _lv_txt_encoded_next(line, &count);
    display.concat(line, count);
    line += count;
    if (*line == '\n') ++line;
    if (*line) display += '\n';
  }
  lv_label_set_text(label, display.c_str());
  lv_point_t measured;
  lv_txt_get_size(&measured, display.c_str(), font, spacing, lineSpacing,
                  QUOTE_TEXT_WIDTH, LV_TEXT_FLAG_EXPAND);
  return measured.y;
}

void updateQuotePage() {
  if (!quotePage) return;
  const auto date = personalToday();
  quoteShownDay = birthday::dateCode(date);
  char dateText[48] = {};
  if (birthday::valid(date)) {
    snprintf(dateText, sizeof(dateText), "%04d-%02d-%02d", date.year, date.month, date.day);
  }
  lv_label_set_text(quoteDateLabel, dateText);
  const bool hasRemote = quoteConfig.url[0] && quoteCache.text[0] && !quoteShowingLocal;
  lv_coord_t contentHeight = setQuoteText(quoteTextLabel,
    hasRemote ? quoteCache.text : DAILY_LOCAL_QUOTES[quoteLocalIndex]);
  const char *author = hasRemote ? quoteCache.author : "";
  if (*author) {
    contentHeight += QUOTE_AUTHOR_GAP + setQuoteText(quoteAuthorLabel, author);
    lv_obj_clear_flag(quoteAuthorLabel, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(quoteAuthorLabel, LV_OBJ_FLAG_HIDDEN);
  }
  const lv_coord_t top = std::max(0, (QUOTE_VIEW_HEIGHT - contentHeight) / 2);
  lv_obj_set_style_pad_top(quoteScroll, top, 0);
  lv_obj_scroll_to_y(quoteScroll, 0, LV_ANIM_OFF);
}

void requestDailyQuote() {
  if (quoteConfig.url[0] && !quoteBusy) quoteManualRequest = true;
}

void stepDailyQuote(int8_t direction) {
  if (!direction) return;
  if (direction > 0 && quoteConfig.url[0] && WiFi.status() == WL_CONNECTED) {
    quoteShowingLocal = false;
    requestDailyQuote();
  } else {
    quoteShowingLocal = true;
    quoteLocalIndex = (quoteLocalIndex + DAILY_LOCAL_COUNT +
                       (direction > 0 ? 1 : -1)) % DAILY_LOCAL_COUNT;
  }
  updateQuotePage();
}

void showQuotePage() {
  if (!quotePage || lowPowerMode) return;
  quotePageVisible = true;
  const auto today = personalToday();
  quoteLocalIndex = birthday::valid(today) ? birthday::ordinal(today) % DAILY_LOCAL_COUNT : 0;
  quoteShowingLocal = false;
  updateQuotePage();
  lv_obj_clear_flag(quotePage, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(quotePage);
}

void hideQuotePage(bool returnToMenu) {
  if (!quotePageVisible) return;
  quotePageVisible = false;
  lv_obj_add_flag(quotePage, LV_OBJ_FLAG_HIDDEN);
  if (returnToMenu && !lowPowerMode) showAppMenu(false);
}

void createQuoteIcon(lv_obj_t *parent, const char *icon, int x, lv_event_cb_t callback) {
  lv_obj_t *button = personalButton(parent, "", x, 405, 56, 0x294742, callback);
  lv_obj_t *label = lv_obj_get_child(button, 0);
  lv_obj_set_style_text_font(label, &lv_font_montserrat_20, LV_PART_MAIN);
  lv_label_set_text(label, icon);
}

void createQuotePage(lv_obj_t *screen) {
  quotePage = lv_obj_create(screen);
  lv_obj_remove_style_all(quotePage);
  lv_obj_set_size(quotePage, SCREEN_WIDTH, SCREEN_HEIGHT);
  lv_obj_set_style_bg_color(quotePage, lv_color_hex(0x101F1D), 0);
  lv_obj_set_style_bg_grad_color(quotePage, lv_color_hex(0x1A3430), 0);
  lv_obj_set_style_bg_grad_dir(quotePage, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_bg_opa(quotePage, LV_OPA_COVER, 0);
  lv_obj_clear_flag(quotePage, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(quotePage, appPageGestureEvent, LV_EVENT_GESTURE, nullptr);
  auto *title = personalLabel(quotePage, "每日一言", 34, 27, 170, 0xECDDBB, &largeQuoteFont);
  lv_obj_set_style_text_letter_space(title, 3, 0);
  quoteDateLabel = personalLabel(quotePage, "", 223, 27, 220, 0xA8C1B4, &largeQuoteFont);
  lv_obj_set_style_text_align(quoteDateLabel, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_t *card = lv_obj_create(quotePage);
  lv_obj_set_pos(card, 28, 87);
  lv_obj_set_size(card, 424, 298);
  lv_obj_set_style_pad_all(card, 0, 0);
  lv_obj_set_style_radius(card, 28, 0);
  lv_obj_set_style_border_width(card, 1, 0);
  lv_obj_set_style_border_color(card, lv_color_hex(0x3B5951), 0);
  lv_obj_set_style_bg_color(card, lv_color_hex(0x1B312F), 0);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(card, LV_OBJ_FLAG_GESTURE_BUBBLE);
  quoteScroll = lv_obj_create(card);
  lv_obj_remove_style_all(quoteScroll);
  lv_obj_align(quoteScroll, LV_ALIGN_CENTER, 0, 0);
  lv_obj_set_size(quoteScroll, 376, QUOTE_VIEW_HEIGHT);
  lv_obj_set_scroll_dir(quoteScroll, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(quoteScroll, LV_SCROLLBAR_MODE_ACTIVE);
  lv_obj_set_style_bg_opa(quoteScroll, LV_OPA_60, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(quoteScroll, lv_color_hex(0xAEC8B9), LV_PART_SCROLLBAR);
  lv_obj_set_style_width(quoteScroll, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(quoteScroll, 2, LV_PART_SCROLLBAR);
  lv_obj_add_flag(quoteScroll, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_set_flex_flow(quoteScroll, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(quoteScroll, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(quoteScroll, QUOTE_AUTHOR_GAP, 0);
  quoteTextLabel = personalLabel(quoteScroll, "", 0, 0, QUOTE_TEXT_WIDTH, 0xFFFAEF, &largeQuoteFont);
  quoteAuthorLabel = personalLabel(quoteScroll, "", 0, 0, QUOTE_TEXT_WIDTH, 0xDCEDE1, &largeQuoteFont);
  for (auto *label : {quoteTextLabel, quoteAuthorLabel}) {
    lv_obj_set_style_text_line_space(label, 8, 0);
    lv_obj_set_style_text_letter_space(label, 2, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  }
  createQuoteIcon(quotePage, LV_SYMBOL_LEFT, 31, [](lv_event_t *) { hideQuotePage(true); });
  createQuoteIcon(quotePage, LV_SYMBOL_REFRESH, 392, [](lv_event_t *) { stepDailyQuote(1); });
  lv_obj_add_flag(quotePage, LV_OBJ_FLAG_HIDDEN);
  updateQuotePage();
}

void serviceDailyQuote() {
  QuoteResult result;
  if (quoteBusy && xQueueReceive(quoteResponses, &result, 0) == pdTRUE) {
    quoteBusy = false;
    if (result.revision == quoteRevision) {
      quoteResultStatus = result.status;
      if (result.status == HTTP_CODE_OK) {
        quoteCache = result;
        preferences.putBytes("quote_cache", &quoteCache, sizeof(quoteCache));
      }
    }
    if (quotePageVisible) updateQuotePage();
  }
  static uint32_t lastCheck = 0;
  const uint32_t now = millis();
  if (now - lastCheck < 1000) return;
  lastCheck = now;
  const auto today = personalToday();
  const int date = birthday::valid(today) ? birthday::dateCode(today) : 0;
  if (quotePageVisible && quoteShownDay != date) {
    quoteLocalIndex = date ? birthday::ordinal(today) % DAILY_LOCAL_COUNT : 0;
    quoteShowingLocal = false;
    updateQuotePage();
  }
  if (!quoteConfig.url[0] || quoteBusy || WiFi.status() != WL_CONNECTED ||
      weatherPageVisible || xiaozhiAudioOwned() ||
      (!quoteManualRequest && (!date || quoteCache.date == date ||
       (quoteNextAttempt && static_cast<int32_t>(now - quoteNextAttempt) < 0)))) return;
  quoteManualRequest = false;
  quoteNextAttempt = now + DAILY_RETRY_MS;
  if (!quoteResponses) quoteResponses = xQueueCreate(1, sizeof(QuoteResult));
  QuoteRequest *request = new (std::nothrow) QuoteRequest{quoteConfig, quoteRevision, date};
  if (quoteResponses && request &&
      xTaskCreate(fetchDailyQuote, "daily_quote", 8192, request, 1, nullptr) == pdPASS) {
    quoteBusy = true;
  } else {
    delete request;
    quoteResultStatus = -113;
  }
  if (quotePageVisible) updateQuotePage();
}

void loadPersonalSettings() {
  loadBirthdaySettings();
  musicTheme = local_music::themeIndex(preferences.getUChar("music_theme", 0));
  applyMusicTheme();
  if (preferences.getBytesLength("quote_config") == sizeof(quoteConfig))
    preferences.getBytes("quote_config", &quoteConfig, sizeof(quoteConfig));
  if (!quoteConfig.url[0]) quoteConfig = {};
  QuoteResult savedQuote;
  if (quoteConfig.url[0] && preferences.getBytesLength("quote_cache") == sizeof(savedQuote) &&
      preferences.getBytes("quote_cache", &savedQuote, sizeof(savedQuote)) == sizeof(savedQuote) &&
      savedQuote.status == HTTP_CODE_OK &&
      savedQuote.configFingerprint == quoteConfigFingerprint(quoteConfig))
    quoteCache = savedQuote;
  else
    quoteCache = {};

}

void sendQuoteSettings() {
  String json = "{\"url\":\"" + jsonEscape(quoteConfig.url) +
    "\",\"field\":\"" + jsonEscape(quoteConfig.textField) +
    "\",\"authorField\":\"" + jsonEscape(quoteConfig.authorField) +
    "\",\"hasToken\":" + (quoteConfig.token[0] ? "true" : "false") +
    ",\"busy\":" + (quoteBusy || (quoteManualRequest && WiFi.status() == WL_CONNECTED)
    ? "true" : "false") +
    ",\"status\":" + String(quoteResultStatus) +
    ",\"text\":\"" + jsonEscape(quoteCache.text) +
    "\",\"author\":\"" + jsonEscape(quoteCache.author) + "\"}";
  server.send(200, "application/json; charset=utf-8", json);
}

bool validQuotePath(const String &path) {
  if (path.length() > 64 || path.startsWith(".") || path.endsWith(".") ||
      path.indexOf("..") >= 0) return false;
  for (size_t i = 0; i < path.length(); ++i) {
    const char c = path[i];
    if (!isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-' && c != '.') return false;
  }
  return true;
}

void saveQuoteSettings() {
  String url = server.arg("url"), field = server.arg("field");
  String authorField = server.arg("authorField"), token = server.arg("token");
  url.trim(); field.trim(); authorField.trim(); token.trim();
  const bool secure = url.startsWith("https://");
  const bool plain = url.startsWith("http://");
  const int hostStart = secure ? 8 : 7;
  int hostEnd = url.indexOf('/', hostStart);
  if (hostEnd < 0) hostEnd = url.length();
  const bool validUrl = url.isEmpty() ||
    ((secure || plain) && hostEnd > hostStart && url.length() < sizeof(quoteConfig.url) &&
     url.indexOf(' ') < 0 && url.indexOf('\r') < 0 && url.indexOf('\n') < 0 &&
     url.substring(hostStart, hostEnd).indexOf('@') < 0);
  if (!validUrl || !validQuotePath(field) || !validQuotePath(authorField) ||
      token.length() >= sizeof(quoteConfig.token) ||
      token.indexOf('\r') >= 0 || token.indexOf('\n') >= 0 || (!secure && !token.isEmpty())) {
    server.send(400, "text/plain; charset=utf-8", "请检查 API 地址、JSON 字段和令牌，令牌需要 HTTPS");
    return;
  }
  QuoteConfig change = {};
  if (!url.isEmpty()) {
    url.toCharArray(change.url, sizeof(change.url));
    field.toCharArray(change.textField, sizeof(change.textField));
    authorField.toCharArray(change.authorField, sizeof(change.authorField));
  }
  // A saved bearer token is scoped to its original URL.
  if (secure && token.isEmpty() && !server.hasArg("clearToken") && url == quoteConfig.url)
    token = quoteConfig.token;
  token.toCharArray(change.token, sizeof(change.token));
  if (preferences.putBytes("quote_config", &change, sizeof(change)) != sizeof(change)) {
    server.send(500, "text/plain; charset=utf-8", "API 设置保存失败");
    return;
  }
  quoteConfig = change;
  quoteCache = {};
  preferences.remove("quote_cache");
  ++quoteRevision;
  quoteResultStatus = 0;
  quoteNextAttempt = 0;
  quoteManualRequest = change.url[0] != 0;
  quoteShowingLocal = false;
  if (quotePageVisible) updateQuotePage();
  sendQuoteSettings();
}

void refreshQuoteFromWeb() {
  if (!quoteConfig.url[0] || WiFi.status() != WL_CONNECTED) {
    server.send(409, "text/plain; charset=utf-8", "请先保存 API 地址，并让设备连接 Wi-Fi");
    return;
  }
  quoteShowingLocal = false;
  requestDailyQuote();
  sendQuoteSettings();
}
