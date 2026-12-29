#include "protocol.h"

#include <cassert>
#include <iostream>
#include <string>

using namespace esphome::bus_t4;

static void check_stream(const Bytes &frame) {
  FrameReader reader;
  for (auto byte : Bytes{0xAA, 0x00, 0x00}) assert(!reader.push(byte));
  for (int pass = 0; pass < 2; ++pass) {
    for (size_t i = 0; i < frame.size(); ++i) assert(reader.push(frame[i]) == (i + 1 == frame.size()));
    assert(reader.frame() == frame);
  }
}

int main() {
  // STOP from img/uart_stop_cmd.png, plus the original project's example frames.
  const Bytes stop{0x55, 0x0C, 0x00, 0x03, 0x00, 0x81, 0x01, 0x05, 0x86, 0x01, 0x82, 0x02, 0x64, 0xE5, 0x0C};
  assert(control_frame(3, 0x81, STOP) == stop);
  assert(control_frame(3, 0x81, SBS) == parse_hex("55 0c 00 03 00 81 01 05 86 01 82 01 64 e6 0c"));
  assert(control_frame(3, 0x581, OPEN) == parse_hex("55 0c 00 03 05 81 01 05 83 01 82 03 64 e4 0c"));
  assert(control_frame(3, 0x581, CLOSE) == parse_hex("55 0c 00 03 05 81 01 05 83 01 82 04 64 e3 0c"));
  const auto get = info_frame(3, 0x66, FOR_CU, DIAG_BB, GET);
  assert(get == parse_hex("55.0D.00.03.00.66.08.06.6B.04.D0.99.00.00.4D.0D"));
  const auto set = info_frame(3, 0x81, FOR_CU, 0x0B, SET, 0, {1});
  assert(set == parse_hex("55.0E.00.03.00.81.08.07.8D.04.0B.A9.00.01.01.A6.0E"));
  assert(read_word(&set[2]) == 3 && read_word(&set[4]) == 0x81);
  check_stream(stop);
  check_stream(get);
  check_stream(set);

  // Robus opening acknowledgement and position reports from img/log2.png.
  check_stream(parse_hex("55.0E.FF.01.00.03.01.07.FB.04.02.83.00.00.00.85.0E"));
  const auto moving = parse_hex("55.0E.FF.01.00.03.01.07.FB.04.40.02.05.2B.00.68.0E");
  check_stream(moving);
  assert(moving[11] == STA_OPENING && read_word(&moving[12]) == 1323);
  check_stream(parse_hex("55.0E.FF.01.00.03.01.07.FB.04.40.02.05.8E.00.CD.0E"));

  for (const auto *text : {"", " ", "01F", "A.B", "FFxx", "0x11", "12-ZZ", "000102"})
    assert(parse_hex(text, 2).empty());
  assert(parse_hex("abcd") == parse_hex("AB:cd"));
  assert(parse_hex(std::string(MAX_FRAME * 2, 'A')).size() == MAX_FRAME);
  assert(parse_hex(std::string(MAX_FRAME * 2 + 2, 'A')).empty());
  assert(!valid_frame({}));
  for (size_t i = 0; i < set.size(); ++i) {
    Bytes damaged = set;
    damaged[i] ^= 1;
    assert(!valid_frame(damaged));
    assert(!valid_frame(Bytes(set.begin(), set.begin() + i)));
    FrameReader reader;
    for (auto byte : damaged) assert(!reader.push(byte));
    reader.reset();  // The UART idle timeout discards a truncated frame.
    for (auto byte : stop) reader.push(byte);
    assert(reader.frame() == stop);
  }

  // A length byte of 255 represents 258 bytes on the wire.
  for (size_t n = 0; n <= MAX_PAYLOAD; ++n) {
    const auto packet = info_frame(0x12AB, 0x34CD, FOR_CU, AUTOCLS, SET, 7, Bytes(n, 0x55));
    assert(packet.size() == n + 16 && packet[12] == 7 && packet[13] == n);
    assert(read_word(&packet[2]) == 0x12AB && read_word(&packet[4]) == 0x34CD);
    check_stream(packet);
  }
  assert(info_frame(1, 2, FOR_CU, AUTOCLS, SET, 0, Bytes(MAX_PAYLOAD + 1)).empty());
  std::cout << "Bus T4 protocol tests passed\n";
}
