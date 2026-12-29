#include "nice-bust4.h"

#include <algorithm>
#include <utility>

#include "esphome/core/alloc_helpers.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::bus_t4 {
using namespace esphome::cover;

static const char *const TAG = "bus_t4.cover";
static constexpr uint32_t DISCOVERY_MS = 10000;
static constexpr uint32_t POSITION_MS = 500;
static constexpr uint32_t BUS_IDLE_MS = 100;
static constexpr uint32_t PROBE_MS = 30000;
static constexpr uint32_t OFFLINE_MS = 3 * PROBE_MS;
static constexpr size_t MAX_PENDING = 32;

void NiceBusT4::ActivityLed::setup() {
  if (pin == nullptr) return;
  pin->setup();
  pin->digital_write(false);
}

void NiceBusT4::ActivityLed::pulse() {
  if (pin == nullptr) return;
  if (!started) pin->digital_write(true);
  started = millis();
}

void NiceBusT4::ActivityLed::update(uint32_t now) {
  if (started && now - *started >= 60) {
    pin->digital_write(false);
    started.reset();
  }
}

CoverTraits NiceBusT4::get_traits() {
  CoverTraits traits;
  traits.set_supports_position(true);
  traits.set_supports_stop(true);
  return traits;
}

void NiceBusT4::setup() {
  rx_led_.setup();
  tx_led_.setup();
  last_probe_ = last_discovery_ = last_activity_ = millis();
  discover_();
}

void NiceBusT4::dump_config() {
  LOG_COVER("", "Nice Bus T4", this);
  ESP_LOGCONFIG(TAG, "  Gateway address: %04X", gateway_);
  if (controller_)
    ESP_LOGCONFIG(TAG, "  Controller address: %04X", *controller_);
  else
    ESP_LOGCONFIG(TAG, "  Waiting for a controller");
}

void NiceBusT4::loop() {
  uint32_t now = millis();
  rx_led_.update(now);
  tx_led_.update(now);
  if (last_reply_ && now - *last_reply_ >= OFFLINE_MS) {
    last_reply_.reset();
    diagnostics_.disconnected();
    input_info_requested_ = false;
    was_moving_ = refresh_after_motion_ = false;
    hardware_info_requested_ = false;
    partial_2_ = partial_3_ = 0;
    output_1_ = output_2_ = 0;
    ESP_LOGW(TAG, "No controller traffic for 90 seconds");
  }
  if (now - last_activity_ >= BUS_IDLE_MS) reader_.reset();

  uint8_t byte;
  while (available() && read_byte(&byte)) {
    last_activity_ = now;
    if (reader_.push(byte)) {
      handle_frame_(reader_.frame());
      reader_.reset();
    }
  }

  // A frame handler may have just updated the probe and position timers.
  now = millis();
  if (now - last_discovery_ >= DISCOVERY_MS) {
    last_discovery_ = now;
    if (pending_.empty() && (!controller_ || !drive_type_ || drive_info_.manufacturer.empty())) discover_();
  }
  // A stationary gate can be silent. Ask for status without moving it.
  if (controller_ && pending_.empty() && poll_due(now, last_probe_, PROBE_MS)) {
    last_probe_ = now;
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, INF_STATUS, GET));
  }
  if (controller_ && !robus_ && current_operation != COVER_OPERATION_IDLE && poll_due(now, last_position_, POSITION_MS) &&
      pending_.empty()) {
    request_position_();
  }

  if (!pending_.empty() && now - last_activity_ >= BUS_IDLE_MS) {
    transmit_(pending_.front());
    pending_.pop_front();
    last_activity_ = millis();
  }
}

void NiceBusT4::enqueue_(Bytes frame) {
  if (frame.empty() || pending_.size() >= MAX_PENDING) {
    ESP_LOGW(TAG, "Cannot queue frame (invalid size or queue full)");
    return;
  }
  pending_.push_back(std::move(frame));
}

void NiceBusT4::transmit_(const Bytes &frame) {
  // Hold TX low for ten bit periods and high for one before the start byte.
  // The UART stays at 19200 baud in both directions.
  const auto result = flush();
  if (result == uart::UARTFlushResult::UART_FLUSH_RESULT_FAILED ||
      result == uart::UARTFlushResult::UART_FLUSH_RESULT_TIMEOUT || !parent_->set_tx_break(true)) {
    ESP_LOGE(TAG, "Cannot start UART break");
    return;
  }
  delayMicroseconds(521);
  if (!parent_->set_tx_break(false)) {
    ESP_LOGE(TAG, "Cannot release UART break");
    mark_failed();
    return;
  }
  delayMicroseconds(52);
  write_array(frame);
  tx_led_.pulse();
  ESP_LOGD(TAG, "TX %s", format_hex_pretty(frame).c_str());
}

bool NiceBusT4::require_controller_() const {
  if (controller_) return true;
  ESP_LOGW(TAG, "Ignoring command until a controller is discovered");
  return false;
}

void NiceBusT4::send_cmd(uint8_t command) {
  if (!require_controller_()) return;
  target_.reset();
  // Never leave a queued movement waiting behind a stop.
  if (command == STOP) pending_.clear();
  enqueue_(control_frame(*controller_, gateway_, command));
}

void NiceBusT4::control(const CoverCall &call) {
  if (call.get_stop()) {
    send_cmd(STOP);
    return;
  }
  if (!call.get_position() || !require_controller_()) return;

  const float goal = *call.get_position();
  target_.reset();
  if (goal == COVER_OPEN || goal == COVER_CLOSED) {
    const bool opening = goal == COVER_OPEN;
    if (current_operation != (opening ? COVER_OPERATION_OPENING : COVER_OPERATION_CLOSING) &&
        (current_operation != COVER_OPERATION_IDLE || published_position_ != goal))
      send_cmd(opening ? OPEN : CLOSE);
    return;
  }

  if (!encoder_ || open_position_ == closed_position_) {
    ESP_LOGW(TAG, "Cannot move to a percentage without encoder feedback");
    request_position_();
    return;
  }
  if (goal == position) {
    if (current_operation != COVER_OPERATION_IDLE) send_cmd(STOP);
    return;
  }
  target_direction_ = goal > position ? COVER_OPERATION_OPENING : COVER_OPERATION_CLOSING;
  if (current_operation != target_direction_) send_cmd(target_direction_ == COVER_OPERATION_OPENING ? OPEN : CLOSE);
  target_ = goal;
}

void NiceBusT4::send_raw_cmd(const std::string &text) {
  auto frame = parse_hex(text);
  if (!valid_frame(frame)) {
    ESP_LOGW(TAG, "Invalid raw frame. Check hex bytes, lengths and checksums");
    return;
  }
  enqueue_(std::move(frame));
}

void NiceBusT4::send_inf_cmd(const std::string &to, const std::string &device, const std::string &field,
                             const std::string &operation, const std::string &offset, bool has_data,
                             const std::string &data) {
  const auto address = parse_hex(to, 2);
  const auto group = parse_hex(device, 1);
  const auto key = parse_hex(field, 1);
  const auto op = parse_hex(operation, 1);
  const auto next = parse_hex(offset, 1);
  const auto payload = has_data ? parse_hex(data, MAX_PAYLOAD) : Bytes{};
  if (address.size() != 2 || group.empty() || key.empty() || op.empty() || next.empty() ||
      (has_data && payload.empty())) {
    ESP_LOGW(TAG, "Invalid information request");
    return;
  }
  enqueue_(info_frame(read_word(address.data()), gateway_, group[0], key[0], op[0], next[0], payload));
}

void NiceBusT4::set_mcu(const std::string &field, const std::string &data) {
  if (!require_controller_()) return;
  const auto key = parse_hex(field, 1);
  const auto payload = parse_hex(data, MAX_PAYLOAD);
  if (key.empty() || payload.empty()) {
    ESP_LOGW(TAG, "Invalid controller setting");
    return;
  }
  enqueue_(info_frame(*controller_, gateway_, FOR_CU, key[0], SET, 0, payload));
}

void NiceBusT4::set_auto_close(bool enabled) {
  if (!require_controller_()) return;
  // Preserve the original switch's paired automatic and photocell settings.
  for (auto field : {AUTOCLS, PH_CLS_ON})
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, field, SET, 0, {uint8_t(enabled)}));
  for (auto field : {AUTOCLS, PH_CLS_ON}) enqueue_(info_frame(*controller_, gateway_, FOR_CU, field, GET));
}

void NiceBusT4::request_inputs() {
  if (!require_controller_()) return;
  enqueue_(info_frame(*controller_, gateway_, FOR_CU, DIAG_BB, GET));
  if (is_robus_r10_())
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, INF_IO, GET));
}

void NiceBusT4::refresh_history() {
  if (controller_ && controller_connected() && is_robus_r10_() && current_operation == COVER_OPERATION_IDLE &&
      pending_.empty())
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, MANEUVER_LOG, GET));
}

void NiceBusT4::request_extra_control(uint8_t command) {
  if (!controller_connected() || !is_robus_r10_() || current_operation != COVER_OPERATION_IDLE || !pending_.empty())
    return;
  if (command == LIGHT_TIMER || command == LIGHT_SW) {
    if (output_1_ == 6 || output_2_ == 6) send_cmd(command);
    return;
  }
  if (command != P_OPN2 && command != P_OPN3) return;
  const auto preset = command == P_OPN2 ? partial_2_ : partial_3_;
  if (position == COVER_CLOSED && preset > closed_position_ && preset < open_position_ && max_position_ &&
      preset <= max_position_)
    send_cmd(command);
  else
    ESP_LOGW(TAG, "Ignoring unconfirmed or out-of-range partial opening");
}

void NiceBusT4::poll_diagnostics() {
  if (!controller_ || !controller_connected() || !is_robus_r10_() || !pending_.empty()) return;
  const auto now = millis();
  const bool moving = current_operation != COVER_OPERATION_IDLE;
  // Skip the extra query if it could delay a position-target stop.
  if (target_) return;
  if (!moving && refresh_after_motion_) {
    refresh_history();
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, DIAG_PAR, GET));
    last_hardware_ = now;
    refresh_after_motion_ = false;
    return;
  }
  const bool waiting = autocls_flag && diagnostics_.travel.endpoint == OPENED && now - opened_at_ < 300000 &&
                       (now - opened_at_ < 5000 || diagnostics_.countdown.read(now, 4000) > 0);
  if (!moving && !hardware_info_requested_) {
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, DIAG_PAR, GET_SUPP_CMD));
    hardware_info_requested_ = true;
    return;
  }
  if (!moving && !input_info_requested_) {
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, INF_IO, GET_SUPP_CMD));
    input_info_requested_ = true;
    return;
  }
  if ((moving || waiting) && poll_due(now, last_hardware_, 900)) {
    last_hardware_ = now;
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, DIAG_PAR, GET));
    return;
  }
  if (poll_due(now, last_photo_poll_, 1900) || poll_due(now, last_io_poll_, 1900)) {
    const bool photo = now - last_photo_poll_ >= now - last_io_poll_;
    (photo ? last_photo_poll_ : last_io_poll_) = now;
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, photo ? DIAG_BB : INF_IO, GET));
    return;
  }
  if (moving || waiting || (last_diagnostic_ && !poll_due(now, last_diagnostic_, 1900))) return;
  last_diagnostic_ = now;
  static constexpr uint8_t FIELDS[] = {
      DIAG_PAR, MANEUVER_LOG, P_COUNT, T_VAL, P_TIME, OUT1, OUT2, INF_P_OPN1, INF_P_OPN2, INF_P_OPN3,
      POS_MIN, POS_MAX, INF_SLOW_OPN, INF_SLOW_CLS, SPEED_OPN, SPEED_CLS, SPEED_SLW_OPN, SPEED_SLW_CLS,
      OPN_PWR, CLS_PWR, PH_CLS_ON, PH_CLS_TIME, BLINK_ON, STAND_BY_ACT, LAMP_TIME, CUR_POS};
  enqueue_(info_frame(*controller_, gateway_, FOR_CU, FIELDS[next_diagnostic_], GET));
  next_diagnostic_ = (next_diagnostic_ + 1) % (sizeof(FIELDS) / sizeof(FIELDS[0]));
  if (!next_diagnostic_) {
    if (!diagnostics_.torque_scale) hardware_info_requested_ = false;
    if (!diagnostics_.output_mask) input_info_requested_ = false;
  }
}

void NiceBusT4::discover_() {
  if (!controller_) {
    ESP_LOGD(TAG, "Looking for Bus T4 devices");
    enqueue_(info_frame(BROADCAST, gateway_, FOR_ALL, WHO, GET));
    enqueue_(info_frame(BROADCAST, gateway_, FOR_ALL, PRD, GET));
    return;
  }
  request_details_(*controller_);
  for (auto field : {TYPE_M, POS_MAX, POS_MIN, INF_STATUS, AUTOCLS, PH_CLS_ON, ALW_CLS_ON})
    enqueue_(info_frame(*controller_, gateway_, FOR_CU, field, GET));
  enqueue_(info_frame(*controller_, gateway_, FOR_CU, MAX_OPN, GET, 0, walky_ ? Bytes{1} : Bytes{}));
  request_position_();
}

void NiceBusT4::request_details_(uint16_t address) {
  for (auto field : {MAN, PRD, HWR, FRM, DSC}) enqueue_(info_frame(address, gateway_, FOR_ALL, field, GET));
}

void NiceBusT4::request_position_() {
  if (!controller_) return;
  last_position_ = millis();
  enqueue_(info_frame(*controller_, gateway_, FOR_CU, CUR_POS, GET, 0, walky_ ? Bytes{1} : Bytes{}));
}

void NiceBusT4::handle_frame_(const Bytes &frame) {
  ESP_LOGD(TAG, "RX %s", format_hex_pretty(frame).c_str());
  const auto source = read_word(&frame[4]);
  if (source == gateway_) return;  // Ignore local echoes.
  rx_led_.pulse();
  if (frame.size() < 16) return;
  if (source == controller_) {
    if (!last_reply_) ESP_LOGI(TAG, "Controller %04X online", source);
    last_reply_ = millis();
    // Background diagnostic reads must not indefinitely postpone a position check.
    if (frame[6] == CMD || (frame[9] == FOR_CU && frame[10] == INF_STATUS)) last_probe_ = *last_reply_;
  }

  const uint8_t device = frame[9];
  const uint8_t field = frame[10];
  const uint8_t code = frame[11];
  if (frame[6] == INF && code == GET_SUPP_CMD - 0x80) {
    if (source == controller_ && read_word(&frame[2]) == gateway_ && device == FOR_CU &&
        is_robus_r10_() && frame[13] == NOERR && frame[12] == frame.size() - 16) {
      const Bytes info(frame.begin() + 14, frame.end() - 2);
      if (field == DIAG_PAR) diagnostics_.hardware_info(info);
      if (field == INF_IO) diagnostics_.input_info(info);
    }
    return;
  }
  if (frame[6] == INF && (code == GET - 0x80 || code == GET - 0x81 || code == SET - 0x80)) {
    if (frame[13] != NOERR) {
      ESP_LOGW(TAG, "Device %04X returned error %02X for field %02X", source, frame[13], field);
      return;
    }
    if (code == GET - 0x81) {
      // Continue a paginated query at the offset returned by the device.
      if (read_word(&frame[2]) == gateway_ && frame[12] != 0)
        enqueue_(info_frame(source, gateway_, device, field, GET, frame[12]));
      return;
    }
    if (code == SET - 0x80) {
      if (source == controller_ && device == FOR_CU && (field == AUTOCLS || field == PH_CLS_ON || field == ALW_CLS_ON))
        enqueue_(info_frame(source, gateway_, FOR_CU, field, GET));
      return;
    }
    if (frame.size() == 16) return;
    const Bytes data(frame.begin() + 14, frame.end() - 2);
    if (device == FOR_ALL)
      handle_identity_(source, field, data);
    else if (device == FOR_CU && source == controller_)
      handle_setting_(field, data);
    return;
  }

  if (device == FOR_OXI && source == receiver_ && frame[13] == NOERR) {
    if (field == 0x26 && code == 0x41 && frame.size() >= 20) {
      diagnostics_.remote_button = frame[14] >> 4;
      ++diagnostics_.remote_events;
      ESP_LOGD(TAG, "OXI button %u", diagnostics_.remote_button);
    }
    if (field == 0x25 && code == 0x01 && frame.size() >= 25)
      ESP_LOGD(TAG, "Remote entry %02X%02X%02X%02X, button %u", frame[19], frame[18], frame[17], frame[16],
               frame[21] + 1);
    return;
  }

  if (source != controller_ || device != FOR_CU || frame.size() < 17 || frame[14] != NOERR) return;
  if (field == RUN - 0x80 || field == STA - 0x80) {
    handle_motion_(code);
    if (field == STA - 0x80 && code != OPENED && code != CLOSED)
      update_position_(read_word(&frame[12]));
    else
      publish_if_changed_();
  }
}

void NiceBusT4::handle_identity_(uint16_t source, uint8_t field, const Bytes &data) {
  if (field == WHO) {
    if (data[0] == FOR_CU && !controller_) {
      controller_ = source;
      last_reply_ = last_probe_ = millis();
      ESP_LOGI(TAG, "Found controller at %04X", source);
      discover_();
    } else if (data[0] == FOR_OXI && !receiver_) {
      receiver_ = source;
      ESP_LOGI(TAG, "Found OXI receiver at %04X", source);
      request_details_(source);
    }
    return;
  }
  if (source != controller_ && source != receiver_) return;
  auto &info = source == controller_ ? drive_info_ : receiver_info_;
  const std::string text(data.begin(), data.end());
  switch (field) {
    case MAN:
      info.manufacturer = text;
      break;
    case PRD:
      info.product = text;
      if (source == controller_) {
        const bool was_walky = walky_;
        walky_ = text.compare(0, 4, "WLA1") == 0;
        robus_ = text.compare(0, 10, "ROBUSHSR10") == 0;
        if (walky_ && !was_walky) {
          enqueue_(info_frame(source, gateway_, FOR_CU, MAX_OPN, GET, 0, {1}));
          request_position_();
        }
      }
      break;
    case HWR:
      info.hardware = text;
      break;
    case FRM:
      info.firmware = text;
      break;
    case DSC:
      info.description = text;
      break;
    default:
      return;
  }
  ESP_LOGD(TAG, "Device %04X, field %02X: %s", source, field, text.c_str());
}

void NiceBusT4::handle_setting_(uint8_t field, const Bytes &data) {
  const uint8_t value = data[0];
  if (is_robus_r10_()) diagnostics_.update(field, data, millis());
  switch (field) {
    case TYPE_M:
      drive_type_ = value;
      ESP_LOGI(TAG, "Drive type %02X", value);
      break;
    case INF_P_OPN2:
    case INF_P_OPN3:
      if (data.size() == 2) (field == INF_P_OPN2 ? partial_2_ : partial_3_) = read_word(data.data());
      break;
    case OUT1:
    case OUT2:
      if (data.size() == 1) (field == OUT1 ? output_1_ : output_2_) = value;
      break;
    case MAX_OPN:
    case POS_MIN:
    case POS_MAX:
    case CUR_POS: {
      if (data.size() < 2) return;
      const auto count = read_word(data.data());
      if (field == CUR_POS) {
        update_position_(walky_ ? data[1] : count);
      } else if (field == MAX_OPN) {
        max_position_ = walky_ ? data[1] : count;
        if (walky_ && max_position_) open_position_ = max_position_;
      } else if (field == POS_MIN) {
        closed_position_ = count;
      } else if (count) {
        open_position_ = count;
      }
      break;
    }
    case INF_STATUS:
      handle_motion_(value);
      publish_if_changed_();
      break;
    case AUTOCLS:
      autocls_flag = value != 0;
      break;
    case PH_CLS_ON:
      photocls_flag = value != 0;
      break;
    case ALW_CLS_ON:
      alwayscls_flag = value != 0;
      break;
  }
}

void NiceBusT4::handle_motion_(uint8_t state) {
  const auto now = millis();
  if (state == OPENED && diagnostics_.travel.endpoint != OPENED) opened_at_ = now;
  diagnostics_.travel.observe(state, now);
  switch (state) {
    case STA_OPENING:
    case OPEN | 0x80:
      current_operation = COVER_OPERATION_OPENING;
      break;
    case STA_CLOSING:
    case CLOSE | 0x80:
      current_operation = COVER_OPERATION_CLOSING;
      break;
    case OPENED:
    case CLOSED:
      // The Road 400 may report no maximum. Use its last observed end position.
      if (state == OPENED && !max_position_ && encoder_ && *encoder_ > closed_position_)
        max_position_ = open_position_ = *encoder_;
      current_operation = COVER_OPERATION_IDLE;
      position = state == OPENED ? COVER_OPEN : COVER_CLOSED;
      target_.reset();
      break;
    case 0x00:  // Unknown
    case 0x01:  // Stopped (status query)
    case 0x0B:  // Travel learning completed
    case STOPPED:
    case PART_OPENED:
    case ENDTIME:
    case STOPPED | 0x80:
    case ENDTIME | 0x80:
      current_operation = COVER_OPERATION_IDLE;
      target_.reset();
      request_position_();
      break;
  }
  const bool moving = current_operation != COVER_OPERATION_IDLE;
  if (was_moving_ && !moving) refresh_after_motion_ = true;
  was_moving_ = moving;
}

void NiceBusT4::update_position_(uint16_t value) {
  last_position_ = millis();
  diagnostics_.encoder = {float(value), last_position_};
  encoder_ = value;
  if (open_position_ == closed_position_) {
    ESP_LOGW(TAG, "Open and closed encoder limits are identical");
    publish_if_changed_();
    return;
  }
  const float fraction = float(value - closed_position_) / (open_position_ - closed_position_);
  position = fraction < 0.007f ? COVER_CLOSED : std::min(fraction, COVER_OPEN);
  if (target_ && ((target_direction_ == COVER_OPERATION_OPENING && position >= *target_) ||
                  (target_direction_ == COVER_OPERATION_CLOSING && position <= *target_)))
    send_cmd(STOP);
  publish_if_changed_();
}

void NiceBusT4::publish_if_changed_() {
  if (published_operation_ != current_operation || published_position_ != position) {
    published_operation_ = current_operation;
    published_position_ = position;
    publish_state();
  }
}

}  // namespace esphome::bus_t4
