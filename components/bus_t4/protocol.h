#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

#include "consts.h"

namespace esphome::bus_t4 {
using Bytes = std::vector<uint8_t>;
constexpr uint16_t BROADCAST = 0x00FF;
constexpr uint8_t START_CODE = 0x55;
constexpr size_t MAX_FRAME = 255 + 3;
constexpr size_t MAX_PAYLOAD = MAX_FRAME - 16;

inline uint16_t read_word(const uint8_t *bytes) { return (uint16_t(bytes[0]) << 8) | bytes[1]; }

// Empty output signals invalid input. Separators are allowed only between bytes.
Bytes parse_hex(std::string_view text, size_t limit = MAX_FRAME);
Bytes control_frame(uint16_t to, uint16_t from, uint8_t command);
Bytes info_frame(uint16_t to, uint16_t from, uint8_t device, uint8_t field, uint8_t operation, uint8_t offset = 0,
                 const Bytes &data = {});
bool valid_frame(const Bytes &frame);

// Some UARTs report the break as one or more zeroes, others omit it.
class FrameReader {
 public:
  bool push(uint8_t byte);
  const Bytes &frame() const { return buffer_; }
  void reset() { buffer_.clear(); }

 private:
  Bytes buffer_;
};
}  // namespace esphome::bus_t4
