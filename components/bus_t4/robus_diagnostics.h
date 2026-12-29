#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "protocol.h"

namespace esphome::bus_t4 {

// Unsigned subtraction handles rollover. A timestamp set just after the loop
// started must not look like nearly 50 days of elapsed time.
inline bool poll_due(uint32_t now, uint32_t last, uint32_t interval) {
  const uint32_t elapsed = now - last;
  return elapsed < 0x80000000U && elapsed >= interval;
}

struct DiagnosticValue {
  float value{NAN};
  uint32_t sampled_at{0};

  float read(uint32_t now, uint32_t ttl = 150000) const { return now - sampled_at < ttl ? value : NAN; }
  // Positive readings change during travel. Never leave a running motor or
  // countdown displayed for a full slow polling cycle after a missed sample.
  float dynamic(uint32_t now) const { return read(now, value == 0 ? 150000 : 4000); }
};

// Learn travel times only from unbroken end-to-end runs. Repeated progress
// packets do not restart the timer. A stop or reversal invalidates the run.
struct TravelTimes {
  float opening{NAN}, closing{NAN};
  uint8_t endpoint{0}, direction{0};
  uint32_t start{0};
  void observe(uint8_t state, uint32_t now) {
    if (state == (OPEN | 0x80)) state = STA_OPENING;
    if (state == (CLOSE | 0x80)) state = STA_CLOSING;
    if (state == STA_OPENING || state == STA_CLOSING) {
      if (direction == state) return;
      direction = endpoint == (state == STA_OPENING ? CLOSED : OPENED) ? state : 0;
      endpoint = 0;
      start = now;
      return;
    }
    const uint32_t duration = now - start;
    if (duration >= 1000 && duration <= 300000) {
      if (direction == STA_OPENING && state == OPENED) opening = duration / 1000.0f;
      if (direction == STA_CLOSING && state == CLOSED) closing = duration / 1000.0f;
    }
    endpoint = state == CLOSED || state == OPENED ? state : 0;
    direction = 0;
  }
};

// ROBUSR10 diagnostics are independent of the motion/position state machine.
struct RobusDiagnostics {
  DiagnosticValue voltage, temperature, count, threshold, pause, stop_input, limits;
  DiagnosticValue errors, obstructions, torque, speed, countdown;
  TravelTimes travel;
  uint16_t torque_scale{0}, speed_scale{0};
  uint8_t remote_button{0};
  uint32_t remote_events{0};
  std::string history;
  uint32_t history_at{0};
  const char *photo{nullptr};
  uint32_t photo_at{0};

  // FG01c's D2 INFO is a list of fourteen big-endian field descriptors.
  // High bit = supported, lower 15 bits = full scale for percent fields.
  void hardware_info(const Bytes &info) {
    if (info.size() != 33 || info[0] != 2 || info[2] != 0xE2 || info[4] != 14) return;
    auto scale = [&](size_t index) -> uint16_t {
      const auto word = read_word(&info[5 + 2 * index]);
      return (word & 0x8000) && word != 0xFFFF ? word & 0x7FFF : 0;
    };
    torque_scale = scale(5);
    speed_scale = scale(10);
  }

  void update_history(const Bytes &data, uint32_t now) {
    if (data.size() != 8) return;
    static constexpr const char *OUTCOMES[] = {"OK", "BlueBUS", "Photocell", "Obstacle", "STOP", "Parameters",
                                               "Duty limit", "Electrical", "Lock command", "Locked", "Encoder obstacle"};
    history_at = now;
    history.clear();
    unsigned hits = 0;
    bool unknown = false;
    if (std::all_of(data.begin(), data.end(), [](uint8_t b) { return b == 0; })) {
      history = "Unverified (all zero)";
      obstructions = {};
      return;
    }
    for (auto code : data) {
      if (!history.empty()) history += " | ";
      if (code < sizeof(OUTCOMES) / sizeof(OUTCOMES[0])) {
        history += OUTCOMES[code];
        if (code == 3 || code == 10) ++hits;
      } else {
        history += "Code " + std::to_string(code);
        unknown = true;
      }
    }
    obstructions = {unknown && hits == 0 ? NAN : float(hits != 0), now};
  }

  const char *history_state(uint32_t now) const {
    return !history.empty() && now - history_at < 150000 ? history.c_str() : "Unknown";
  }

  float remaining(uint32_t now) const {
    const float target = threshold.read(now);
    const float used = count.read(now);
    if (!(target > 0) || std::isnan(used)) return NAN;
    return std::max(0.0f, target - used);
  }

  void update(uint8_t field, const Bytes &data, uint32_t now) {
    if (data.empty() || std::all_of(data.begin(), data.end(), [](uint8_t b) { return b == 0xFF; })) return;
    switch (field) {
      case MANEUVER_LOG:
        update_history(data, now);
        break;
      case DIAG_BB:
        // PHOTO is one specific BlueBUS slot. Other beams and radio edges
        // must not contribute to this reading. Keep the raw signal polarity.
        if (data.size() != 27) return;
        photo_at = now;
        if (data[1] & 0x10)
          photo = "Bus unavailable";
        else if (!(data[2] & 1))
          photo = "Not detected";
        else if (data[12] & 0x80)
          photo = "Standby";
        else if ((data[6] & 1) || ((data[0] & 8) && (data[10] & 1)))
          photo = "Fault";
        else
          photo = (data[11] & data[19] & 1) ? "On" : "Off";
        break;
      case INF_IO:
        if (data.size() != 14) return;
        stop_input = {float(data[0] & 1), now};
        limits = {float(data[2] & 3), now};
        errors = {float(data[10] & 0x1F), now};
        break;
      case DIAG_PAR: {
        if (data.size() != 28 || std::all_of(data.begin(), data.end(), [](uint8_t b) { return b == 0; })) return;
        const auto volts = read_word(&data[8]);
        const auto temp = read_word(&data[14]);
        const auto seconds = read_word(&data[2]);
        countdown = {seconds < 0x8000 ? float(seconds) : NAN, now};
        auto percent = [&](size_t offset, uint16_t scale) -> float {
          const auto raw = read_word(&data[offset]);
          return scale && raw <= scale ? 100.0f * raw / scale : NAN;
        };
        torque = {percent(10, torque_scale), now};
        speed = {percent(20, speed_scale), now};
        voltage = {volts < 0x8000 ? float(volts) : NAN, now};
        // Sign-magnitude, with unavailable values on unpopulated fields.
        const float signed_temp = float(temp & 0x7FFF) * (temp & 0x8000 ? -1 : 1);
        temperature = {temp == 0xFFFF || temp == 0x8000 ? NAN : signed_temp, now};
        break;
      }
      case P_COUNT:
      case T_VAL:
        if (data.size() == 4) {
          const uint32_t cycles = (uint32_t(read_word(data.data())) << 16) | read_word(&data[2]);
          DiagnosticValue &counter = field == P_COUNT ? count : threshold;
          counter = DiagnosticValue{float(cycles), now};
        }
        break;
      case P_TIME:
        if (data.size() == 1) pause = {float(data[0]), now};
        break;
    }
  }

  const char *photo_state(uint32_t now) const {
    return photo && now - photo_at < 150000 ? photo : "Unknown";
  }

  const char *stop_state(uint32_t now) const {
    const float input = stop_input.read(now);
    return std::isnan(input) ? "Unknown" : (input ? "Normal" : "Triggered or fault");
  }

  const char *limit_state(uint32_t now) const {
    const float flags = limits.read(now);
    if (std::isnan(flags)) return "Unknown";
    static constexpr const char *STATES[] = {"Neither", "Open", "Closed", "Both"};
    return STATES[static_cast<unsigned>(flags)];
  }
};

}  // namespace esphome::bus_t4
