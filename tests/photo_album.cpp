#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using std::min;
using String = std::string;
constexpr uint8_t IMAGE_SLOT_COUNT = 4, IMAGE_PREVIOUS_KEY_PIN = 0, IMAGE_NEXT_KEY_PIN = 18;
constexpr uint32_t IMAGE_KEY_DEBOUNCE_MS = 35;
constexpr size_t IMAGE_BYTES = 480 * 480 * 2;
constexpr char LEGACY_IMAGE_PATH[] = "/clock.rgb565";
constexpr char IMAGE_TEMP_PATH[] = "/upload.tmp";
constexpr char IMAGE_BACKUP_PATH[] = "/image.prev";
constexpr const char *IMAGE_SLOT_PATHS[] = {"/clock0", "/clock1", "/clock2", "/clock3"};

struct File {
  size_t length;
  explicit operator bool() const { return length != 0; }
  size_t size() const { return length; }
  void close() const {}
};
struct TestFilesystem {
  std::map<std::string, size_t> files;
  bool exists(const char *path) const { return files.count(path); }
  File open(const char *path, int) const { return {exists(path) ? files.at(path) : 0}; }
  bool remove(const char *path) { return files.erase(path) != 0; }
  bool rename(const char *from, const char *to) {
    if (!exists(from)) return false;
    files[to] = files.at(from);
    return remove(from);
  }
} LittleFS;
struct TestPreferences {
  std::map<std::string, std::vector<uint8_t>> data;
  uint8_t getUChar(const char *key, uint8_t fallback) const {
    return data.count(key) ? data.at(key).front() : fallback;
  }
  size_t putUChar(const char *key, uint8_t value) { data[key] = {value}; return 1; }
  size_t getBytes(const char *key, void *out, size_t length) const {
    if (!data.count(key) || data.at(key).size() > length) return 0;
    const auto &value = data.at(key);
    memcpy(out, value.data(), value.size());
    return value.size();
  }
  size_t getBytesLength(const char *key) const { return data.count(key) ? data.at(key).size() : 0; }
  size_t putBytes(const char *key, const void *value, size_t length) {
    const auto *bytes = static_cast<const uint8_t *>(value);
    data[key] = {bytes, bytes + length};
    return length;
  }
  String getString(const char *key, const char *fallback) const {
    if (!data.count(key)) return fallback;
    const auto &value = data.at(key);
    return String(value.begin(), value.end());
  }
  size_t putString(const char *key, const String &value) {
    data[key] = {value.begin(), value.end()};
    return value.length();
  }
  bool remove(const char *key) { return data.erase(key) != 0; }
} preferences;

#define IRAM_ATTR
constexpr int FILE_READ = 0, HIGH = 1, INPUT_PULLUP = 2, FALLING = 3;
using gpio_num_t = int;
void noInterrupts() {}
void interrupts() {}
uint32_t esp_random() { return 113u; }
void detachInterrupt(int) {}
int digitalPinToInterrupt(int pin) { return pin; }
void gpio_intr_disable(int) {}
void gpio_reset_pin(int) {}
void pinMode(int, int) {}
int digitalRead(int) { return HIGH; }
uint32_t millis() { return 0; }
void attachInterrupt(int, void (*)(), int) {}
struct TestSerial {
  void println(const char *) {}
  void printf(const char *, ...) {}
} Serial;
uint8_t imageCount = 0, imageCurrentSlot = 0, imageHeadSlot = 0, albumImageLimit = IMAGE_SLOT_COUNT;
bool imageReloadRequested = false, albumAutoSwitchEnabled = false;
bool controlPanelVisible = false, appMenuVisible = false, calendarPageVisible = false;
bool quotePageVisible = false, xiaozhiPageVisible = false, analogClockVisible = false;
bool levelPageVisible = false, woodenFishPageVisible = false, birthdayGiftPageVisible = false;
bool desktopStandbyVisible = false, batteryPageVisible = false, alarmPageVisible = false;
bool musicPageVisible = false, weatherPageVisible = false, lowPowerMode = false;
bool screenFadeTransitionActive = false;
int8_t albumImageStepRequested = 0;
uint32_t nextAlbumAutoSwitchAt = 0, albumSwitchMinutes = 30, activeBrightness = 0;
String uploadError;
void markUserActivity() {}
void beginScreenFade(uint32_t) {}
void endScreenFade(uint32_t) {}
bool loadBackgroundImage() { return true; }
void *lv_scr_act() { return nullptr; }
void lv_obj_invalidate(void *) {}
void lv_refr_now(void *) {}
void handleGlobalNavigationStep(int8_t) {}
constexpr int LV_OBJ_FLAG_HIDDEN = 1;
void *backgroundImage = nullptr;
void lv_obj_add_flag(void *, int) {}

#include "../arduino/08_LVGL_Clock/clock_images.inc"

void upload(const char *label = "") {
  LittleFS.files[IMAGE_TEMP_PATH] = IMAGE_BYTES;
  assert(commitUploadedImageToHistory(label));
}

int main() {
  LittleFS.files[LEGACY_IMAGE_PATH] = IMAGE_BYTES;
  initializeImageHistory();
  assert(imageCount == 1 && imageCurrentSlot == 0);
  assert(!LittleFS.exists(LEGACY_IMAGE_PATH));
  assert(LittleFS.exists(IMAGE_SLOT_PATHS[0]));
  assert(imageAlbumName(0) == "照片 1");

  upload("First named photo");
  upload("Lake");
  upload("Mountain");
  assert(imageCount == 4 && imageCurrentSlot == 3);
  assert(imageAlbumName(2) == "Lake");
  assert(setImageAlbumName(2, "Sunset"));
  assert(imageAlbumName(2) == "Sunset");

  assert(deleteImageAlbumSlot(1));
  upload("Reuse hole");
  assert(imageCurrentSlot == 1 && imageCount == 4);
  initializeImageHistory();
  assert(imageAlbumName(2) == "Sunset");
  upload();
  assert(imageCurrentSlot == 0 && imageCount == 4);
  upload();
  assert(imageCurrentSlot == 2 && imageCount == 4);
  assert(imageAlbumName(2) == "照片 3");

  assert(deleteImageAlbumSlot(2));
  assert(imageCount == 3 && imageCurrentSlot == 0 && imageHeadSlot == 0);
  assert(!LittleFS.exists(IMAGE_SLOT_PATHS[2]));
  assert(!deleteImageAlbumSlot(2));
  assert(clearImageHistory());
  assert(imageCount == 0 && currentImagePath() == nullptr);
  puts("Photo album storage passed legacy migration, rename persistence, sparse FIFO replacement and deletion.");
}
