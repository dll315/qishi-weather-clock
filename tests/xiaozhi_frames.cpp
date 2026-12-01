#include "../arduino/08_LVGL_Clock/src/personal/xiaozhi_frames.h"

using namespace xiaozhi_wire;

constexpr bool roundTrips(int version, size_t length) {
  uint8_t message[opusLimit + 16] = {};
  const auto header = writeHeader(version, message, length, 0x12345678);
  message[header] = 0x3C;
  const uint8_t *opus = nullptr;
  size_t decoded = 0;
  return unpack(version, message, header + length, opus, decoded) &&
    decoded == length && opus[0] == 0x3C &&
    (version != 2 || number(message + 8, 4) == 0x12345678);
}

constexpr bool rejectsMalformedVersions() {
  uint8_t frame[20] = {};
  writeHeader(2, frame, 8, 0);
  const uint8_t *opus = nullptr;
  size_t length = 0;
  if (unpack(2, frame, sizeof(frame), opus, length)) return false;
  writeHeader(3, frame, 2, 0);
  frame[0] = 1;
  return !unpack(3, frame, 6, opus, length) &&
    !unpack(3, frame, 1, opus, length) &&
    !unpack(1, frame, 0, opus, length);
}

static_assert(roundTrips(1, 3), "Version 1 raw Opus");
static_assert(roundTrips(2, 1275), "Version 2 uses network byte order");
static_assert(roundTrips(3, 500), "Version 3 supports a 16-bit payload length");
static_assert(rejectsMalformedVersions(), "Invalid payloads must be rejected");

// ESP-IDF emits a callback for each buffer read within one WebSocket frame.
// FIN is already set on the first callback of a final frame.
constexpr bool assemblesSocketChunksAndContinuations() {
  SocketMessage<5> message;
  const char first[] = "ab";
  const char second[] = "cd";
  const char third[] = "e";
  return message.append(1, false, 0, 2, first, 2) == SocketResult::Pending &&
    message.append(9, true, 0, 0, nullptr, 0) == SocketResult::Pending &&
    message.append(0, true, 0, 3, second, 2) == SocketResult::Pending &&
    message.append(0, true, 2, 3, third, 1) == SocketResult::Complete &&
    message.opcode == 1 && message.used == 5 && message.data[2] == 'c' && message.data[4] == 'e';
}

constexpr bool rejectsBrokenSocketFrames() {
  SocketMessage<4> message;
  const char data[] = "ab";
  return message.append(0, true, 0, 2, data, 2) == SocketResult::Invalid &&
    message.append(1, true, 0, 4, data, 2) == SocketResult::Pending &&
    message.append(1, true, 3, 4, data, 1) == SocketResult::Invalid &&
    message.append(2, true, 0, 5, data, 2) == SocketResult::Invalid &&
    message.append(2, true, 0, 2, data, 2) == SocketResult::Complete;
}

static_assert(assemblesSocketChunksAndContinuations());
static_assert(rejectsBrokenSocketFrames());
