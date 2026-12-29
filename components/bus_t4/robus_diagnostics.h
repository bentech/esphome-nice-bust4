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

struct LoadTrend {
  float baseline{NAN};
  unsigned trips{0}, elevated{0};
  void observe(float torque) {
    if (std::isnan(torque)) return;
    // Compare like directions only. Do not train on a sustained rise.
    if (trips >= 5 && torque >= baseline + std::max(5.0f, baseline * 0.25f)) {
      ++elevated;
      return;
    }
    elevated = 0;
    baseline = trips == 0 ? torque : baseline + (torque - baseline) / std::min(10U, trips + 1);
    ++trips;
  }
};

// Only uninterrupted end-to-end runs contribute to the load baseline.
struct TravelTimes {
  float opening{NAN}, closing{NAN};
  uint8_t endpoint{0}, direction{0}, moving{0};
  uint32_t start{0}, journeys{0}, reversals{0}, stops{0};
  float peak{NAN}, average{NAN}, minimum_voltage{NAN};
  float sum{0}, high{0}, low{NAN};
  unsigned samples{0};
  LoadTrend opening_load, closing_load;
  const char *last_trip{"No complete journey"};
  bool close_interrupted{false}, observed{false}, away{false};
  uint32_t away_since{0};

  void sample(float load, float voltage) {
    if (!direction) return;
    if (voltage > 0 && (std::isnan(low) || voltage < low)) low = voltage;
    if (std::isnan(load)) return;
    high = std::max(high, load);
    sum += load;
    ++samples;
  }

  float elevated() const {
    if (opening_load.elevated >= 3 || closing_load.elevated >= 3) return 1;
    return opening_load.trips >= 5 && closing_load.trips >= 5 ? 0 : NAN;
  }

  float away_seconds(uint32_t now) const {
    if (!observed) return NAN;
    return away ? float((now - away_since) / 1000) : 0;
  }

  void observe(uint8_t state, uint32_t now) {
    // A status poll during an auto-close delay may report pause or idle.
    // Remember an already observed open endpoint, never infer a new one.
    if (!moving && endpoint == OPENED && (state == STA_PAUSED || state == 0x01)) return;
    if (state == (OPEN | 0x80)) state = STA_OPENING;
    if (state == (CLOSE | 0x80)) state = STA_CLOSING;
    if (state == CLOSED) {
      observed = true;
      away = close_interrupted = false;
    } else if (state == OPENED || state == STA_OPENING || state == STA_CLOSING || state == PART_OPENED) {
      if (!away) away_since = now;
      observed = away = true;
    }
    if (state == STA_OPENING || state == STA_CLOSING) {
      if (moving == state) return;
      if (moving) {
        ++reversals;
        if (moving == STA_CLOSING) close_interrupted = true;
      }
      moving = state;
      direction = endpoint == (state == STA_OPENING ? CLOSED : OPENED) ? state : 0;
      endpoint = 0;
      start = now;
      sum = high = 0;
      low = NAN;
      samples = 0;
      return;
    }
    const uint32_t duration = now - start;
    const bool complete = (direction == STA_OPENING && state == OPENED) ||
                          (direction == STA_CLOSING && state == CLOSED);
    if (complete && duration >= 1000 && duration <= 300000) {
      ++journeys;
      const bool up = direction == STA_OPENING;
      (up ? opening : closing) = duration / 1000.0f;
      last_trip = up ? "Opened" : "Closed";
      minimum_voltage = low;
      peak = samples ? high : NAN;
      average = samples ? sum / samples : NAN;
      if (samples >= 5 && samples * 2000 >= duration)
        (up ? opening_load : closing_load).observe(average);
    } else if (moving && (state == STOPPED || state == 1 || state == ENDTIME ||
                          state == (STOPPED | 0x80) || state == (ENDTIME | 0x80))) {
      ++stops;
      if (moving == STA_CLOSING) close_interrupted = true;
    }
    endpoint = state == CLOSED || state == OPENED ? state : 0;
    moving = direction = 0;
  }
};

// ROBUSR10 diagnostics are independent of the motion/position state machine.
struct RobusDiagnostics {
  DiagnosticValue voltage, temperature, count, threshold, pause, stop_input, limits;
  DiagnosticValue errors, obstructions, torque, speed, countdown;
  DiagnosticValue bus_load, light_seconds, outputs, supply, input_type, encoder;
  DiagnosticValue open_limit, closed_limit, preset[3], slowdown[2], drive_speed[2], slow_speed[2], force[2];
  DiagnosticValue output_mode[2], close_photo, photo_delay, pre_flash, standby_enabled, light_timer;
  uint16_t bus_scale{0};
  uint8_t output_mask{0}, supply_mask{0};
  bool has_input_type{false};
  uint32_t losses{0}, photo_changes{0}, stop_trips{0};
  uint32_t clock_seconds{0}, last_photo{0}, last_stop{0}, last_fault{0};
  std::string fault;
  void record_fault(const char *reason) {
    fault = reason;
    last_fault = clock_seconds;
  }
  void disconnected() {
    auto previous = travel;
    auto old_losses = losses, changes = photo_changes, stops = stop_trips;
    auto p = last_photo, s = last_stop, clock = clock_seconds;
    *this = {};
    losses = old_losses + 1;
    photo_changes = changes;
    stop_trips = stops;
    last_photo = p;
    last_stop = s;
    clock_seconds = clock;
    travel = previous;
    travel.observed = travel.away = false;
    travel.endpoint = travel.direction = travel.moving = 0;
    record_fault("Controller offline");
  }

  void input_info(const Bytes &info) {
    if (info.size() != 19 || info[0] != 1 || info[2] != 0xE1 || info[4] != 14) return;
    output_mask = info[9];
    has_input_type = info[10] & 1;
    supply_mask = info[14];
  }

  const char *stop_type(uint32_t now) const {
    static constexpr const char *NAMES[] = {"Not set", "B1", "B2", "Normally closed", "Normally open",
                                           "Out of range", "Sensitive edge"};
    const float code = input_type.read(now);
    return code >= 0 && code < 7 ? NAMES[static_cast<unsigned>(code)] : "Unknown";
  }
  const char *assignment(unsigned index, uint32_t now) const {
    const float code = output_mode[index].read(now, 600000);
    if (std::isnan(code)) return "Unknown";
    switch (static_cast<int>(code)) {
      case 0: return "Unused";
      case 1: return "Gate status";
      case 2: return "Open indicator";
      case 3: return "Closed indicator";
      case 4: return "Maintenance";
      case 5: return "Flashing lamp";
      case 6: return "Courtesy light";
      default: return "Other assignment";
    }
  }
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
    bus_scale = scale(3);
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
      case DIAG_BB: {
        // PHOTO is one specific BlueBUS slot. Other beams and radio edges
        // must not contribute to this reading. Keep the raw signal polarity.
        if (data.size() != 27) return;
        const std::string prior = now - photo_at < 10000 ? photo_state(now) : "Unknown";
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
        if ((prior == "On" || prior == "Off") && (std::string(photo) == "On" || std::string(photo) == "Off") &&
            prior != photo) {
          ++photo_changes;
          last_photo = clock_seconds;
        }
        if (std::string(photo) == "Fault" && prior != photo) record_fault("PHOTO fault");
        break;
      }
      case INF_IO: {
        if (data.size() != 14) return;
        if (!(data[0] & 1) && stop_input.read(now, 10000) == 1) {
          ++stop_trips;
          last_stop = clock_seconds;
          record_fault("STOP input interrupted");
        }
        if (has_input_type) input_type = {float(data[5]), now};
        outputs = {float(data[4]), now};
        supply = {float(data[9]), now};
        const auto bits = data[10] & 0x1F;
        if (bits && errors.read(now) != bits)
          record_fault(bits & 4 ? "STOP circuit" : bits & 2 ? "BlueBUS" : bits & 1 ? "Position" : "Settings");
        stop_input = {float(data[0] & 1), now};
        limits = {float(data[2] & 3), now};
        errors = {float(data[10] & 0x1F), now};
        break;
      }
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
        bus_load = {percent(6, bus_scale), now};
        const auto light = read_word(&data[4]);
        light_seconds = {light < 0x8000 ? float(light) : NAN, now};
        speed = {percent(20, speed_scale), now};
        voltage = {volts < 0x8000 ? float(volts) : NAN, now};
        travel.sample(torque.value, voltage.value);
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
      default: {
        DiagnosticValue *dest = nullptr;
        switch (field) {
          case CUR_POS: dest = &encoder; break;
          case POS_MIN: dest = &closed_limit; break;
          case POS_MAX: dest = &open_limit; break;
          case INF_P_OPN1: case INF_P_OPN2: case INF_P_OPN3: dest = &preset[field - INF_P_OPN1]; break;
          case INF_SLOW_OPN: case INF_SLOW_CLS: dest = &slowdown[field - INF_SLOW_OPN]; break;
        }
        if (dest && data.size() == 2) *dest = {float(read_word(data.data())), now};
        if (data.size() != 1) return;
        switch (field) {
          case SPEED_OPN: case SPEED_CLS: dest = &drive_speed[field - SPEED_OPN]; break;
          case SPEED_SLW_OPN: case SPEED_SLW_CLS: dest = &slow_speed[field - SPEED_SLW_OPN]; break;
          case OPN_PWR: case CLS_PWR: dest = &force[field - OPN_PWR]; break;
          case OUT1: case OUT2: dest = &output_mode[field - OUT1]; break;
          case PH_CLS_ON: dest = &close_photo; break;
          case PH_CLS_TIME: dest = &photo_delay; break;
          case BLINK_ON: dest = &pre_flash; break;
          case STAND_BY_ACT: dest = &standby_enabled; break;
          case LAMP_TIME: dest = &light_timer; break;
          default: return;
        }
        *dest = {float(data[0]), now};
      }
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
