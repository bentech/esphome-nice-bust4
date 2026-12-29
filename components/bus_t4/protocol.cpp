#include "protocol.h"

namespace esphome::bus_t4 {

Bytes parse_hex(std::string_view text, size_t limit) {
  Bytes result;
  int high = -1;
  for (char c : text) {
    int digit;
    if (c >= '0' && c <= '9')
      digit = c - '0';
    else if (c >= 'A' && c <= 'F')
      digit = c - 'A' + 10;
    else if (c >= 'a' && c <= 'f')
      digit = c - 'a' + 10;
    else if (high == -1 && (c == ' ' || c == '.' || c == ':' || c == '\t' || c == '\n' || c == '\r'))
      continue;
    else
      return {};

    if (high == -1) {
      high = digit;
    } else {
      if (result.size() == limit) return {};
      result.push_back(static_cast<uint8_t>((high << 4) | digit));
      high = -1;
    }
  }
  if (high != -1) return {};
  return result;
}

static uint8_t checksum(const Bytes &frame, size_t begin, size_t end) {
  uint8_t value = 0;
  for (size_t i = begin; i < end; ++i) value ^= frame[i];
  return value;
}

static Bytes make_frame(uint16_t to, uint16_t from, uint8_t type, const Bytes &body) {
  const auto length = static_cast<uint8_t>(8 + body.size());
  Bytes frame{START_CODE,    length, uint8_t(to >> 8),        uint8_t(to), uint8_t(from >> 8),
              uint8_t(from), type,   uint8_t(body.size() + 1)};
  frame.reserve(length + 3);
  frame.push_back(checksum(frame, 2, 8));
  frame.insert(frame.end(), body.begin(), body.end());
  frame.push_back(checksum(body, 0, body.size()));
  frame.push_back(length);
  return frame;
}

Bytes control_frame(uint16_t to, uint16_t from, uint8_t command) {
  // DPRO924 requires the final command parameter to be 0x64.
  return make_frame(to, from, CMD, {CONTROL, RUN, command, 0x64});
}

Bytes info_frame(uint16_t to, uint16_t from, uint8_t device, uint8_t field, uint8_t operation, uint8_t offset,
                 const Bytes &data) {
  if (data.size() > MAX_PAYLOAD) return {};
  Bytes body{device, field, operation, offset, uint8_t(data.size())};
  body.insert(body.end(), data.begin(), data.end());
  return make_frame(to, from, INF, body);
}

bool valid_frame(const Bytes &frame) {
  return frame.size() >= 15 && frame[0] == START_CODE && size_t(frame[1]) + 3 == frame.size() &&
         frame.back() == frame[1] && frame[7] + 7 == frame[1] && checksum(frame, 2, 8) == frame[8] &&
         checksum(frame, 9, frame.size() - 2) == frame[frame.size() - 2];
}

bool FrameReader::push(uint8_t byte) {
  if (buffer_.size() >= 2 && buffer_.size() >= size_t(buffer_[1]) + 3) reset();
  if (buffer_.empty() && byte != START_CODE) return false;
  buffer_.push_back(byte);
  if ((buffer_.size() == 2 && byte < 12) || (buffer_.size() == 8 && byte + 7 != buffer_[1]) ||
      (buffer_.size() == 9 && byte != checksum(buffer_, 2, 8))) {
    reset();
    return false;
  }
  if (buffer_.size() < 2 || buffer_.size() != size_t(buffer_[1]) + 3) return false;
  if (valid_frame(buffer_)) return true;
  reset();
  return false;
}

}  // namespace esphome::bus_t4
