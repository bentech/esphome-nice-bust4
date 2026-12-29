#pragma once

#include <deque>
#include <optional>
#include <string>

#include "esphome/components/cover/cover.h"
#include "esphome/components/uart/uart.h"
#include "esphome/core/component.h"
#include "esphome/core/gpio.h"
#include "protocol.h"
#include "robus_diagnostics.h"

namespace esphome::bus_t4 {

class NiceBusT4 : public cover::Cover, public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  cover::CoverTraits get_traits() override;

  void set_from_address(uint16_t address) { gateway_ = address; }
  void set_to_address(uint16_t address) { controller_ = address; }
  void set_rx_led(GPIOPin *pin) { rx_led_.pin = pin; }
  void set_tx_led(GPIOPin *pin) { tx_led_.pin = pin; }
  bool controller_connected() const { return last_reply_.has_value(); }
  const std::string &product() const { return drive_info_.product; }
  const std::string &firmware() const { return drive_info_.firmware; }
  void send_cmd(uint8_t command);
  void send_raw_cmd(const std::string &text);
  void send_inf_cmd(const std::string &to, const std::string &device, const std::string &field,
                    const std::string &operation, const std::string &offset, bool has_data, const std::string &data);
  void set_mcu(const std::string &field, const std::string &data);
  void request_inputs();
  void poll_diagnostics();
  void set_diagnostic_clock(uint32_t seconds) { diagnostics_.clock_seconds = seconds; }
  void refresh_history();
  void request_extra_control(uint8_t command);
  const RobusDiagnostics &diagnostics() const { return diagnostics_; }
  void set_auto_close(bool enabled);

  bool autocls_flag{false};
  bool photocls_flag{false};
  bool alwayscls_flag{false};

 protected:
  void control(const cover::CoverCall &call) override;

 private:
  struct ActivityLed {
    GPIOPin *pin{nullptr};
    std::optional<uint32_t> started;
    void setup();
    void pulse();
    void update(uint32_t now);
  };

  struct DeviceInfo {
    std::string manufacturer;
    std::string product;
    std::string hardware;
    std::string firmware;
    std::string description;
  };

  bool require_controller_() const;
  void enqueue_(Bytes frame);
  void transmit_(const Bytes &frame);
  void discover_();
  void request_details_(uint16_t address);
  void request_position_();
  void handle_frame_(const Bytes &frame);
  void handle_identity_(uint16_t source, uint8_t field, const Bytes &data);
  void handle_setting_(uint8_t field, const Bytes &data);
  void handle_motion_(uint8_t state);
  void update_position_(uint16_t value);
  void publish_if_changed_();

  uint16_t gateway_{0x0066};
  std::optional<uint16_t> controller_;
  std::optional<uint16_t> receiver_;
  DeviceInfo drive_info_;
  DeviceInfo receiver_info_;
  RobusDiagnostics diagnostics_;
  uint32_t last_diagnostic_{0};
  uint32_t last_hardware_{0};
  uint32_t last_photo_poll_{0}, last_io_poll_{0};
  bool input_info_requested_{false};
  uint32_t opened_at_{0};
  bool refresh_after_motion_{false};
  bool was_moving_{false};
  bool hardware_info_requested_{false};
  bool is_robus_r10_() const { return product().compare(0, 8, "ROBUSR10") == 0; }
  uint16_t partial_2_{0}, partial_3_{0};
  uint8_t output_1_{0}, output_2_{0};
  size_t next_diagnostic_{0};
  uint8_t drive_type_{0};
  bool walky_{false};
  bool robus_{false};

  uint16_t max_position_{0};
  uint16_t open_position_{2048};
  uint16_t closed_position_{0};
  std::optional<uint16_t> encoder_;
  std::optional<float> target_;
  cover::CoverOperation target_direction_{cover::COVER_OPERATION_IDLE};
  cover::CoverOperation published_operation_{cover::COVER_OPERATION_IDLE};
  float published_position_{-1};

  FrameReader reader_;
  std::deque<Bytes> pending_;
  ActivityLed rx_led_;
  ActivityLed tx_led_;
  std::optional<uint32_t> last_reply_;
  uint32_t last_probe_{0};
  uint32_t last_activity_{0};
  uint32_t last_discovery_{0};
  uint32_t last_position_{0};
};

}  // namespace esphome::bus_t4
