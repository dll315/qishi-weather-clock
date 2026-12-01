#pragma once

#include <cstddef>
#include <cstdint>

namespace xiaozhi_wire {

constexpr size_t opusLimit = 1275;

enum class SocketResult { Pending, Complete, Invalid };

template <size_t Capacity>
struct SocketMessage {
  size_t used = 0;
  uint8_t opcode = 0;
  uint8_t data[Capacity] = {};
  bool awaitingContinuation = false;
  size_t frameBytes = 0;

  constexpr SocketResult append(uint8_t op, bool fin, int offset, int length,
                                const char *chunk, int count) {
    if (op >= 8) return SocketResult::Pending;  // Interleaved control frame.
    if (offset < 0 || length < offset || count < 0 || count > length - offset ||
        (count && !chunk) || op > 2) return invalid();

    if (offset == 0) {
      if (frameBytes || (op == 0 && !awaitingContinuation) ||
          (op != 0 && awaitingContinuation)) return invalid();
      if (op != 0) {
        opcode = op;
        used = 0;
      }
      if (static_cast<size_t>(length) > Capacity - used) return invalid();
    } else if (static_cast<size_t>(offset) != frameBytes) {
      return invalid();
    }

    if (static_cast<size_t>(count) > Capacity - used) return invalid();
    for (int i = 0; i < count; ++i) data[used++] = static_cast<uint8_t>(chunk[i]);
    frameBytes += count;
    if (offset + count < length) return SocketResult::Pending;

    frameBytes = 0;
    awaitingContinuation = !fin;
    return fin ? SocketResult::Complete : SocketResult::Pending;
  }

  constexpr SocketResult invalid() {
    used = frameBytes = 0;
    opcode = 0;
    awaitingContinuation = false;
    return SocketResult::Invalid;
  }
};

constexpr size_t headerSize(int version) {
  return version == 2 ? 16 : version == 3 ? 4 : 0;
}

constexpr void putNumber(uint8_t *output, size_t bytes, uint32_t value) {
  for (size_t i = bytes; i > 0; --i) {
    output[i - 1] = static_cast<uint8_t>(value);
    value >>= 8;
  }
}

constexpr uint32_t number(const uint8_t *data, size_t bytes) {
  uint32_t value = 0;
  for (size_t i = 0; i < bytes; ++i) value = (value << 8) | data[i];
  return value;
}

constexpr size_t writeHeader(int version, uint8_t *header, size_t bytes, uint32_t time) {
  const size_t length = headerSize(version);
  for (size_t i = 0; i < length; ++i) header[i] = 0;
  if (version == 2) {
    header[1] = 2;
    putNumber(header + 8, 4, time);
    putNumber(header + 12, 4, bytes);
  } else if (version == 3) {
    putNumber(header + 2, 2, bytes);
  }
  return length;
}

constexpr bool unpack(int version, const uint8_t *message, size_t length,
                      const uint8_t *&opus, size_t &bytes) {
  const size_t header = headerSize(version);
  if (length <= header || length - header > opusLimit) return false;
  if (version == 2 && (number(message, 2) != 2 || number(message + 2, 2) != 0 ||
      number(message + 12, 4) != length - header)) return false;
  if (version == 3 && (message[0] != 0 ||
      number(message + 2, 2) != length - header)) return false;
  opus = message + header;
  bytes = length - header;
  return true;
}

} // namespace xiaozhi_wire
