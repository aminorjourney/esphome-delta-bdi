#pragma once

#include "esphome/core/defines.h"

#if defined(USE_ESP32) && defined(USE_DELTA_BDI_CLIENT)

#include <esp_gattc_api.h>

#include "esphome/components/ble_client/ble_client.h"
#include "esphome/components/esp32_ble_tracker/esp32_ble_tracker.h"
#include "esphome/core/component.h"

#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_TIME
#include "esphome/components/time/real_time_clock.h"
#endif

#include "controls.h"
#include "listener.h"
#include "protocol.h"

namespace esphome::delta_bdi {

namespace espbt = esphome::esp32_ble_tracker;

// Hub for one inverter: owns the BLE link, opening sequence, request pacing, keep-alive and data freshness.
// It never builds frames itself (see protocol.h). When the link drops, entities keep their last good value.
class DeltaBdi : public ble_client::BLEClientNode, public DeltaBdiListener, public PollingComponent {
#ifdef USE_SENSOR
  SUB_SENSOR(grid_power)
  SUB_SENSOR(load_power)
  SUB_SENSOR(solar_power)
  SUB_SENSOR(grid_frequency)
  SUB_SENSOR(truck_dc_power)
  SUB_SENSOR(truck_dc_voltage)
  SUB_SENSOR(truck_dc_current)
  SUB_SENSOR(battery_charge_power)
  SUB_SENSOR(battery_discharge_power)
  SUB_SENSOR(battery_level)
  SUB_SENSOR(battery_health)
  SUB_SENSOR(battery_status_code)
  SUB_SENSOR(data_age)
  SUB_SENSOR(dark_start_battery_voltage)
  SUB_SENSOR(inverter_state_code)
  SUB_SENSOR(op_state_code)
  SUB_SENSOR(grid_presence_code)
  SUB_SENSOR(busbar_rating)
#ifdef USE_DELTA_BDI_CAUTION
  SUB_SENSOR(dark_start_shutdown)
#endif
#ifdef USE_DELTA_BDI_WRITES
  SUB_SENSOR(gate_time_left)
#endif
#ifdef USE_DELTA_BDI_GRID_CODE
  SUB_SENSOR(grid_nominal_voltage)
#endif
#endif
#ifdef USE_BINARY_SENSOR
  SUB_BINARY_SENSOR(link_connected)
  SUB_BINARY_SENSOR(fault)
  SUB_BINARY_SENSOR(grid_present)
  SUB_BINARY_SENSOR(grid_relay_closed)
  SUB_BINARY_SENSOR(grid_meter_online)
  SUB_BINARY_SENSOR(solar_meter_online)
  SUB_BINARY_SENSOR(cloud_connected)
  SUB_BINARY_SENSOR(battery_installed)
#ifdef USE_DELTA_BDI_GRID_CODE
  SUB_BINARY_SENSOR(fixed_power_enabled)
  SUB_BINARY_SENSOR(fixed_power_factor_enabled)
  SUB_BINARY_SENSOR(volt_var_enabled)
  SUB_BINARY_SENSOR(freq_watt_enabled)
  SUB_BINARY_SENSOR(volt_watt_enabled)
#endif
#endif
#ifdef USE_TEXT_SENSOR
  SUB_TEXT_SENSOR(running_mode)
  SUB_TEXT_SENSOR(grid_status)
  SUB_TEXT_SENSOR(grid_profile)
  SUB_TEXT_SENSOR(battery_state)
  SUB_TEXT_SENSOR(power_stage_faults)
  SUB_TEXT_SENSOR(grid_safety_faults)
  SUB_TEXT_SENSOR(energy_management_faults)
  SUB_TEXT_SENSOR(system_faults)
  SUB_TEXT_SENSOR(truck_dc_converter_faults)
  SUB_TEXT_SENSOR(backup_transfer_faults)
  SUB_TEXT_SENSOR(battery_faults)
  SUB_TEXT_SENSOR(power_stage_fault_code)
  SUB_TEXT_SENSOR(grid_safety_fault_code)
  SUB_TEXT_SENSOR(energy_management_fault_code)
  SUB_TEXT_SENSOR(system_fault_code)
  SUB_TEXT_SENSOR(truck_dc_converter_fault_code)
  SUB_TEXT_SENSOR(backup_transfer_fault_code)
  SUB_TEXT_SENSOR(battery_fault_code)
  SUB_TEXT_SENSOR(unidentified_40390)
  SUB_TEXT_SENSOR(unidentified_40392)
  SUB_TEXT_SENSOR(unidentified_40396)
  SUB_TEXT_SENSOR(model)
  SUB_TEXT_SENSOR(serial_number)
  SUB_TEXT_SENSOR(system_version)
  SUB_TEXT_SENSOR(power_version)
  SUB_TEXT_SENSOR(safety_version)
  SUB_TEXT_SENSOR(d2d_version)
  SUB_TEXT_SENSOR(whb_version)
  SUB_TEXT_SENSOR(installation_type)
  SUB_TEXT_SENSOR(fingerprint)
#ifdef USE_DELTA_BDI_GRID_CODE
  SUB_TEXT_SENSOR(power_priority)
#endif
#ifdef USE_DELTA_BDI_DANGER
  SUB_TEXT_SENSOR(danger_prompt)
#endif
#ifdef USE_DELTA_BDI_WRITES
  SUB_TEXT_SENSOR(control_status)
#endif
#endif

 public:
  DeltaBdi() { this->parent_ = nullptr; }
  void setup() override;
  void update() override;
  void dump_config() override;
  void gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                           esp_ble_gattc_cb_param_t *param) override;

  bool is_link_up() const { return this->link_up_; }
  bool is_fresh() const;
  bool writes_allowed() const { return this->fingerprint_known_; }
#ifdef USE_TIME
  void set_clock(time::RealTimeClock *clock) { this->clock_ = clock; }
#endif
#if defined(USE_SENSOR) && defined(USE_DELTA_BDI_GRID_CODE)
  void set_grid_code_sensor(uint16_t addr, sensor::Sensor *sensor);
#endif

#ifdef USE_DELTA_BDI_CAUTION
  void request_write(uint16_t addr, int32_t value);
  void request_sleep(bool asleep);
  void set_acknowledge(bool on);
  void republish_control(uint16_t addr);
#ifdef USE_NUMBER
  void add_control_number(DeltaBdiNumber *number) {
    if (this->number_count_ < MAX_CONTROL_NUMBERS)
      this->numbers_[this->number_count_++] = number;
  }
#endif
#ifdef USE_SELECT
  void set_operating_mode_select(DeltaBdiModeSelect *select) { this->operating_mode_select_ = select; }
#endif
#ifdef USE_DATETIME_TIME
  void add_control_time(DeltaBdiTime *time) {
    if (this->time_count_ < MAX_CONTROL_TIMES)
      this->times_[this->time_count_++] = time;
  }
#endif
#ifdef USE_SWITCH
  void set_acknowledge_risk_switch(DeltaBdiAcknowledgeSwitch *sw) { this->acknowledge_risk_switch_ = sw; }
  void set_sleep_mode_switch(DeltaBdiSleepSwitch *sw) { this->sleep_mode_switch_ = sw; }
  void set_solar_only_switch(DeltaBdiSolarOnlySwitch *sw) { this->solar_only_switch_ = sw; }
#endif
#endif

#ifdef USE_DELTA_BDI_DANGER
  void danger_select(const char *label);
  void danger_confirm(const std::string &typed);
#ifdef USE_SELECT
  void set_danger_action_select(DeltaBdiDangerSelect *select) { this->danger_action_select_ = select; }
#endif
#ifdef USE_TEXT
  void set_danger_confirm_text(DeltaBdiDangerText *text) { this->danger_confirm_text_ = text; }
#endif
#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
  void trip_time_select(uint16_t addr, float seconds);
#ifdef USE_NUMBER
  void set_trip_time_number(uint16_t addr, DeltaBdiTripTimeNumber *number);
#endif
#endif
#endif

 protected:
  enum FaultWord : uint8_t {
    FAULT_POWER_STAGE,
    FAULT_GRID_SAFETY,
    FAULT_ENERGY_MANAGEMENT,
    FAULT_SYSTEM,
    FAULT_BATTERY,
    FAULT_TRUCK_DC,
    FAULT_BACKUP_TRANSFER,
  };

  bool send_(const Frame &frame);
  void start_opening_();
  void reset_link_();
  void check_freshness_();
  void check_keepalive_();
  void handle_reply_(const Reply &reply);
  void handle_read_(uint16_t addr, uint32_t value);
  void handle_framed_(const Reply &reply);
  void set_fault_(FaultWord word, uint32_t bits);
  void update_grid_status_();
  void observe_unidentified_(size_t index, uint16_t addr, uint32_t value);
  bool send_identity_read_();
#ifdef USE_DELTA_BDI_GRID_CODE
  bool send_grid_code_read_();
  bool handle_grid_code_read_(uint16_t addr, uint32_t value);
#endif
  size_t poll_count_() const;
  const ReadSpec &poll_spec_(size_t index) const;
#ifdef USE_DELTA_BDI_WRITES
  bool send_write_step_();
  void handle_write_reply_(const Reply &reply);
  void queue_write_(const Frame &frame, uint16_t addr, int32_t value, bool danger);
  void check_writes_();
  bool grid_connected_() const;
  void publish_status_(const char *format, ...) __attribute__((format(printf, 2, 3)));
  void publish_dark_start_down_();
#endif
#ifdef USE_DELTA_BDI_CAUTION
  void publish_control_(uint16_t addr, uint32_t value);
  void check_acknowledge_();
  void publish_acknowledge_(bool on);
  bool control_value_(uint16_t addr, uint32_t *value) const;
  void publish_switches_();
#endif
#ifdef USE_DELTA_BDI_DANGER
  void end_danger_(const char *prompt);
  void queue_danger_(const DangerAction *action);
  void abort_danger_(const char *reason);
  void watch_value_(uint16_t addr, uint32_t value);
  bool watched_value_(uint16_t addr, uint32_t *value) const;
  void publish_danger_prompt_(const char *prompt);
  DangerGate danger_gate_() const;
#endif
  bool send_poll_read_();
  void handle_identity_framed_(const Reply &reply);
  void set_identity_field_(char *field, const char *value);
  void update_battery_(size_t index, uint32_t version);
  void update_fingerprint_();
  bool is_own_advert(const ble_device_base::ESPBTDevice &device, const char *model) override;
#ifdef USE_TEXT_SENSOR
  void publish_fault_text_(text_sensor::TextSensor *sensor, const char *const *names, uint32_t bits);
  void publish_code_text_(text_sensor::TextSensor *sensor, const char *name, uint32_t code);
#endif

  Reassembler reassembler_;
  uint16_t notify_handle_{0};
  uint16_t write_handle_{0};
  bool link_up_{false};
  bool stale_{true};
  uint32_t tick_{0};
  size_t next_read_{0};
  size_t next_framed_{0};
  bool framed_due_{false};
  uint32_t last_rx_ms_{0};
  uint32_t last_good_ms_{0};
  uint32_t fault_words_{0};
  uint32_t whb_{0};
  int16_t grid_w_{0};
  int16_t truck_w_{0};
  int16_t truck_decivolts_{0};
  bool have_whb_{false};
  GridStatus grid_status_{GridStatus::UNKNOWN};
  bool grid_status_known_{false};
  uint32_t unidentified_last_[3]{};
  bool unidentified_seen_[3]{};
  Identity identity_;
  size_t identity_next_{0};
  bool identity_pending_{false};
  int32_t utility_code_{-1};
#ifdef USE_DELTA_BDI_GRID_CODE
  size_t grid_code_next_{0};
  bool grid_code_pending_{false};
#ifdef USE_SENSOR
  sensor::Sensor *grid_code_sensors_[GRID_CODE_SETTINGS_COUNT]{};
#endif
#endif
  enum class Battery : uint8_t { UNKNOWN, PRESENT, ABSENT };
  Battery battery_{Battery::UNKNOWN};
  uint8_t bms_seen_{0};
  uint8_t bms_present_{0};
  char fingerprint_[FINGERPRINT_LEN]{};
  bool fingerprint_known_{false};
#ifdef USE_DELTA_BDI_WRITES
  enum class WriteState : uint8_t { IDLE, QUEUED, AWAIT_ACK, READBACK, AWAIT_READBACK };
  WriteState write_state_{WriteState::IDLE};
  Frame write_frame_buf_;
  uint16_t write_addr_{0};
  int32_t write_value_{0};
  bool write_is_danger_{false};
#ifdef USE_DELTA_BDI_DANGER
  const DangerAction *write_action_{nullptr};
  uint8_t write_step_{0};
#endif
  bool dark_start_reported_{false};
#ifdef USE_TIME
  time::RealTimeClock *clock_{nullptr};
#endif
#endif
#ifdef USE_DELTA_BDI_DANGER
  DangerChallenge challenge_;
  struct WatchedValue {
    uint16_t addr;
    uint32_t value;
  };
  WatchedValue watched_[12]{};
  size_t watched_count_{0};
#ifdef USE_SELECT
  DeltaBdiDangerSelect *danger_action_select_{nullptr};
#endif
#ifdef USE_TEXT
  DeltaBdiDangerText *danger_confirm_text_{nullptr};
#endif
#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
  TripTimeAction trip_action_;
  void publish_trip_time_(int index, uint32_t raw);
#ifdef USE_NUMBER
  DeltaBdiTripTimeNumber *trip_time_numbers_[TRIP_TIME_LIMITS_COUNT]{};
#endif
#endif
#endif
#ifdef USE_DELTA_BDI_CAUTION
  Acknowledge acknowledge_;
  bool acknowledge_on_{false};
  uint32_t control_values_[16]{};
  uint16_t control_seen_{0};
#ifdef USE_NUMBER
  static constexpr size_t MAX_CONTROL_NUMBERS = 5;
  DeltaBdiNumber *numbers_[MAX_CONTROL_NUMBERS]{};
  size_t number_count_{0};
#endif
#ifdef USE_DATETIME_TIME
  static constexpr size_t MAX_CONTROL_TIMES = 2;
  DeltaBdiTime *times_[MAX_CONTROL_TIMES]{};
  size_t time_count_{0};
#endif
#ifdef USE_SELECT
  DeltaBdiModeSelect *operating_mode_select_{nullptr};
#endif
#ifdef USE_SWITCH
  DeltaBdiAcknowledgeSwitch *acknowledge_risk_switch_{nullptr};
  DeltaBdiSleepSwitch *sleep_mode_switch_{nullptr};
  DeltaBdiSolarOnlySwitch *solar_only_switch_{nullptr};
#endif
#endif
};

}  // namespace esphome::delta_bdi

#endif  // USE_ESP32 && USE_DELTA_BDI_CLIENT
