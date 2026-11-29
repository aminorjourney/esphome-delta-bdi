#include "delta_bdi.h"

#if defined(USE_ESP32) && defined(USE_DELTA_BDI_CLIENT)

#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <cstring>

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::delta_bdi {

ESPHOME_LOG_TAG(TAG, "delta_bdi");

static const char *const SERVICE_UUID = "ee6d7170-88c6-11e8-b444-060400ef5315";
static const char *const WRITE_CHAR_UUID = "ee6d7171-88c6-11e8-b444-060400ef5315";
static const char *const NOTIFY_CHAR_UUID = "ee6d7172-88c6-11e8-b444-060400ef5315";

// Opening sequence, timed as the app does it: serial-number read at 200 ms, 0x66 handshake at 700 ms, polling from
// 1.2 s. Without it the E4_BDI (2026-11 firmware) ignores every read and drops the link after ~9 s.
static constexpr uint32_t OPEN_SERIAL_DELAY_MS = 200;
static constexpr uint32_t OPEN_HANDSHAKE_DELAY_MS = 700;
static constexpr uint32_t OPEN_DONE_DELAY_MS = 1200;
static constexpr uint32_t KEEPALIVE_AFTER_MS = 25000;
static constexpr uint32_t FRESH_FOR_MS = 30000;
static constexpr uint32_t FRESHNESS_INTERVAL_MS = 5000;
static constexpr uint32_t KEEPALIVE_INTERVAL_MS = 1000;
static constexpr uint32_t IDENTITY_INTERVAL_MS = 600000;
#ifdef USE_DELTA_BDI_GRID_CODE
static constexpr uint32_t GRID_CODE_INTERVAL_MS = 1800000;
#endif
#ifdef USE_DELTA_BDI_WRITES
static constexpr uint32_t WRITE_CHECK_MS = 1000;
static constexpr uint32_t WRITE_TIMEOUT_MS = 3000;
#endif

// One request per 500 ms tick, which the E4_BDI accepts as of its 2026-11 firmware. WHB status (grid flags) and
// running mode get fixed slots every 5 s so outages show quickly; while off grid, truck DC voltage and power do too.
// One framed-protocol fault word goes every 8 s, and everything else is round-robin (~19 s per register, ~26 s
// off grid).
static constexpr uint32_t SCHEDULE_PERIOD = 10;
static constexpr uint32_t SCHEDULE_WHB_SLOT = 0;
static constexpr uint32_t SCHEDULE_MODE_SLOT = 5;
static constexpr uint32_t SCHEDULE_TRUCK_V_SLOT = 2;
static constexpr uint32_t SCHEDULE_TRUCK_P_SLOT = 7;
static constexpr uint32_t FRAMED_PERIOD = 16;
static constexpr uint32_t FRAMED_SLOT = 3;

static constexpr int16_t NOT_AVAILABLE = -1;

void DeltaBdi::setup() {
  this->set_interval("freshness", FRESHNESS_INTERVAL_MS, [this]() { this->check_freshness_(); });
  this->set_interval("keepalive", KEEPALIVE_INTERVAL_MS, [this]() { this->check_keepalive_(); });
  this->set_interval("identity", IDENTITY_INTERVAL_MS, [this]() {
    if (!this->link_up_)
      return;
    this->identity_next_ = 0;
    this->identity_pending_ = true;
    this->bms_seen_ = 0;
  });
#ifdef USE_DELTA_BDI_WRITES
  this->set_interval("write_checks", WRITE_CHECK_MS, [this]() { this->check_writes_(); });
#endif
#ifdef USE_DELTA_BDI_GRID_CODE
  this->set_interval("grid_code", GRID_CODE_INTERVAL_MS, [this]() {
    this->grid_code_next_ = 0;
    this->grid_code_pending_ = this->link_up_;
  });
#endif
}

void DeltaBdi::dump_config() {
  ESP_LOGCONFIG(TAG, "Delta BDI:");
  LOG_UPDATE_INTERVAL(this);
#ifdef USE_DELTA_BDI_CAUTION
  ESP_LOGCONFIG(TAG, "  Caution controls: compiled in");
#endif
#ifdef USE_DELTA_BDI_DANGER
  ESP_LOGCONFIG(TAG, "  Danger controls: compiled in (%u actions)", unsigned(DANGER_ACTIONS_COUNT));
#endif
#ifdef USE_SENSOR
  LOG_SENSOR("  ", "Grid power", this->grid_power_sensor_);
  LOG_SENSOR("  ", "Load power", this->load_power_sensor_);
  LOG_SENSOR("  ", "Solar power", this->solar_power_sensor_);
  LOG_SENSOR("  ", "Grid frequency", this->grid_frequency_sensor_);
  LOG_SENSOR("  ", "Truck DC power", this->truck_dc_power_sensor_);
  LOG_SENSOR("  ", "Truck DC voltage", this->truck_dc_voltage_sensor_);
  LOG_SENSOR("  ", "Truck DC current", this->truck_dc_current_sensor_);
  LOG_SENSOR("  ", "Battery charge power", this->battery_charge_power_sensor_);
  LOG_SENSOR("  ", "Battery discharge power", this->battery_discharge_power_sensor_);
  LOG_SENSOR("  ", "Battery level", this->battery_level_sensor_);
  LOG_SENSOR("  ", "Battery health", this->battery_health_sensor_);
  LOG_SENSOR("  ", "Battery status code", this->battery_status_code_sensor_);
  LOG_SENSOR("  ", "Data age", this->data_age_sensor_);
  LOG_SENSOR("  ", "Dark start battery voltage", this->dark_start_battery_voltage_sensor_);
  LOG_SENSOR("  ", "Inverter state code", this->inverter_state_code_sensor_);
  LOG_SENSOR("  ", "Op state code", this->op_state_code_sensor_);
  LOG_SENSOR("  ", "Grid presence code", this->grid_presence_code_sensor_);
  LOG_SENSOR("  ", "Busbar rating", this->busbar_rating_sensor_);
#ifdef USE_DELTA_BDI_WRITES
  LOG_SENSOR("  ", "Gate time left", this->gate_time_left_sensor_);
#endif
#endif
#ifdef USE_BINARY_SENSOR
  LOG_BINARY_SENSOR("  ", "Link connected", this->link_connected_binary_sensor_);
  LOG_BINARY_SENSOR("  ", "Fault", this->fault_binary_sensor_);
  LOG_BINARY_SENSOR("  ", "Grid present", this->grid_present_binary_sensor_);
  LOG_BINARY_SENSOR("  ", "Grid relay closed", this->grid_relay_closed_binary_sensor_);
  LOG_BINARY_SENSOR("  ", "Grid meter online", this->grid_meter_online_binary_sensor_);
  LOG_BINARY_SENSOR("  ", "Solar meter online", this->solar_meter_online_binary_sensor_);
  LOG_BINARY_SENSOR("  ", "Cloud connected", this->cloud_connected_binary_sensor_);
  LOG_BINARY_SENSOR("  ", "Battery installed", this->battery_installed_binary_sensor_);
#endif
#ifdef USE_TEXT_SENSOR
  LOG_TEXT_SENSOR("  ", "Running mode", this->running_mode_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Grid status", this->grid_status_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Grid profile", this->grid_profile_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Battery state", this->battery_state_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Power stage faults", this->power_stage_faults_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Grid safety faults", this->grid_safety_faults_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Energy management faults", this->energy_management_faults_text_sensor_);
  LOG_TEXT_SENSOR("  ", "System faults", this->system_faults_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Truck DC converter faults", this->truck_dc_converter_faults_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Backup transfer faults", this->backup_transfer_faults_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Battery faults", this->battery_faults_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Power stage fault code", this->power_stage_fault_code_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Grid safety fault code", this->grid_safety_fault_code_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Energy management fault code", this->energy_management_fault_code_text_sensor_);
  LOG_TEXT_SENSOR("  ", "System fault code", this->system_fault_code_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Truck dc converter fault code", this->truck_dc_converter_fault_code_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Backup transfer fault code", this->backup_transfer_fault_code_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Battery fault code", this->battery_fault_code_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Unidentified 40390", this->unidentified_40390_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Unidentified 40392", this->unidentified_40392_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Unidentified 40396", this->unidentified_40396_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Model", this->model_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Serial number", this->serial_number_text_sensor_);
  LOG_TEXT_SENSOR("  ", "System version", this->system_version_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Power version", this->power_version_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Safety version", this->safety_version_text_sensor_);
  LOG_TEXT_SENSOR("  ", "D2D version", this->d2d_version_text_sensor_);
  LOG_TEXT_SENSOR("  ", "WHB version", this->whb_version_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Installation type", this->installation_type_text_sensor_);
  LOG_TEXT_SENSOR("  ", "Fingerprint", this->fingerprint_text_sensor_);
#endif
}

bool DeltaBdi::is_fresh() const { return this->last_good_ms_ != 0 && millis() - this->last_good_ms_ < FRESH_FOR_MS; }

bool DeltaBdi::send_(const Frame &frame) {
  if (frame.empty()) {
    ESP_LOGW(TAG, "Refused to send a frame that is not on the allowlist");
    return false;
  }
  if (this->write_handle_ == 0)
    return false;
  this->reassembler_.reset();
  ESP_LOGV(TAG, "tx %s", format_hex_pretty(frame.data, frame.len).c_str());
  esp_err_t err = esp_ble_gattc_write_char(this->parent_->get_gattc_if(), this->parent_->get_conn_id(),
                                           this->write_handle_, frame.len, const_cast<uint8_t *>(frame.data),
                                           ESP_GATT_WRITE_TYPE_NO_RSP, ESP_GATT_AUTH_REQ_NONE);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "write_char failed: %d", err);
    return false;
  }
  return true;
}

void DeltaBdi::update() {
  if (!this->link_up_)
    return;
  uint32_t t = ++this->tick_;
  if (t % FRAMED_PERIOD == FRAMED_SLOT)
    this->framed_due_ = true;
#ifdef USE_DELTA_BDI_WRITES
  if (this->send_write_step_())
    return;
#endif
  uint32_t slot = t % SCHEDULE_PERIOD;
  if (slot == SCHEDULE_WHB_SLOT || slot == SCHEDULE_MODE_SLOT) {
    this->send_(read_frame(slot == SCHEDULE_WHB_SLOT ? REG_WHB_STATUS : REG_RUNNING_MODE));
    return;
  }
  bool off_grid = this->have_whb_ && !(this->whb_ & WHB_GRID_RELAY_CLOSED);
  if (off_grid && (slot == SCHEDULE_TRUCK_V_SLOT || slot == SCHEDULE_TRUCK_P_SLOT)) {
    this->send_(read_frame(slot == SCHEDULE_TRUCK_V_SLOT ? REG_TRUCK_DC_VOLTAGE : REG_TRUCK_DC_POWER));
    return;
  }
  if (this->identity_pending_ && this->send_identity_read_())
    return;
#ifdef USE_DELTA_BDI_GRID_CODE
  // Every other tick, so live values keep updating while the settings are read.
  if (this->grid_code_pending_ && (t & 1) && this->send_grid_code_read_())
    return;
#endif
  if (this->framed_due_) {
    this->framed_due_ = false;
    const FramedSpec &l = FRAMED_FAULT_READS[this->next_framed_];
    this->next_framed_ = (this->next_framed_ + 1) % FRAMED_FAULT_READS_COUNT;
    this->send_(framed_request(l.cmd, l.sub));
    return;
  }
  this->send_poll_read_();
}

bool DeltaBdi::send_identity_read_() {
  size_t i = this->identity_next_++;
  if (i < FRAMED_IDENTITY_READS_COUNT)
    return this->send_(framed_request(FRAMED_IDENTITY_READS[i].cmd, FRAMED_IDENTITY_READS[i].sub));
  i -= FRAMED_IDENTITY_READS_COUNT;
  if (i < IDENTITY_READS_COUNT)
    return this->send_(read_frame(IDENTITY_READS[i].addr));
  this->identity_pending_ = false;
  return false;
}

#ifdef USE_DELTA_BDI_GRID_CODE
// These registers hold the settings only for utility codes below 10, so wait until the code has been read.
bool DeltaBdi::send_grid_code_read_() {
  if (this->utility_code_ < 0)
    return false;
  if (uint32_t(this->utility_code_) >= GRID_CODE_UTILITY_CODE_LIMIT) {
    this->grid_code_pending_ = false;
    return false;
  }
  for (;;) {
    size_t i = this->grid_code_next_++;
    if (i < GRID_CODE_SETTINGS_COUNT) {
#ifdef USE_SENSOR
      if (this->grid_code_sensors_[i] != nullptr)
        return this->send_(read_frame(GRID_CODE_SETTINGS[i].read.addr));
#endif
#if defined(USE_DELTA_BDI_DANGER_TRIP_TIMES) && defined(USE_NUMBER)
      int t = find_trip_time(GRID_CODE_SETTINGS[i].read.addr);
      if (t >= 0 && this->trip_time_numbers_[t] != nullptr)
        return this->send_(read_frame(GRID_CODE_SETTINGS[i].read.addr));
#endif
      continue;
    }
    i -= GRID_CODE_SETTINGS_COUNT;
    if (i < GRID_CODE_OTHER_READS_COUNT)
      return this->send_(read_frame(GRID_CODE_OTHER_READS[i].addr));
    if (i == GRID_CODE_OTHER_READS_COUNT)
      return this->send_(framed_request(FRAMED_GRID_VOLTAGE.cmd, FRAMED_GRID_VOLTAGE.sub));
    this->grid_code_pending_ = false;
    return false;
  }
}

bool DeltaBdi::handle_grid_code_read_(uint16_t addr, uint32_t value) {
  if (addr == REG_GRID_FUNCTIONS) {
#ifdef USE_BINARY_SENSOR
    uint32_t flags = value & 0xFFFF;
    PUBLISH_STATE(this->fixed_power_enabled_binary_sensor_, (flags & GRID_FN_FIXED_POWER) != 0);
    PUBLISH_STATE(this->fixed_power_factor_enabled_binary_sensor_, (flags & GRID_FN_FIXED_POWER_FACTOR) != 0);
    PUBLISH_STATE(this->volt_var_enabled_binary_sensor_, (flags & GRID_FN_VOLT_VAR) != 0);
    PUBLISH_STATE(this->freq_watt_enabled_binary_sensor_, (flags & GRID_FN_FREQ_WATT) != 0);
    PUBLISH_STATE(this->volt_watt_enabled_binary_sensor_, (flags & GRID_FN_VOLT_WATT) != 0);
#endif
    return true;
  }
  if (addr == REG_POWER_PRIORITY) {
#ifdef USE_TEXT_SENSOR
    this->publish_code_text_(this->power_priority_text_sensor_,
                             value == 1   ? "Active"
                             : value == 0 ? "Reactive"
                                          : nullptr,
                             value);
#endif
    return true;
  }
  int i = find_grid_code_setting(addr);
  if (i < 0)
    return false;
#ifdef USE_SENSOR
  PUBLISH_STATE(this->grid_code_sensors_[i], decode_grid_code(GRID_CODE_SETTINGS[i], value));
#endif
#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
  this->publish_trip_time_(find_trip_time(addr), value);
#endif
  return true;
}

#ifdef USE_SENSOR
void DeltaBdi::set_grid_code_sensor(uint16_t addr, sensor::Sensor *sensor) {
  int i = find_grid_code_setting(addr);
  if (i >= 0)
    this->grid_code_sensors_[i] = sensor;
}
#endif
#endif

// With no battery reported, battery registers aren't polled, which leaves the other registers more time. The
// identity check on each connect and every 10 minutes turns polling back on if a battery appears.
size_t DeltaBdi::poll_count_() const {
  size_t n = POLL_READS_COUNT;
#ifdef USE_DELTA_BDI_CAUTION
  n += CONTROL_READS_COUNT;
#endif
#ifdef USE_DELTA_BDI_DANGER
  n += DANGER_READS_COUNT;
#endif
  return n;
}

const ReadSpec &DeltaBdi::poll_spec_(size_t index) const {
  if (index < POLL_READS_COUNT)
    return POLL_READS[index];
  index -= POLL_READS_COUNT;
#ifdef USE_DELTA_BDI_CAUTION
  if (index < CONTROL_READS_COUNT)
    return CONTROL_READS[index];
  index -= CONTROL_READS_COUNT;
#endif
#ifdef USE_DELTA_BDI_DANGER
  if (index < DANGER_READS_COUNT)
    return DANGER_READS[index];
#endif
  return POLL_READS[0];
}

bool DeltaBdi::send_poll_read_() {
  const size_t total = this->poll_count_();
  for (size_t n = 0; n < total; n++) {
    const ReadSpec &r = this->poll_spec_(this->next_read_);
    this->next_read_ = (this->next_read_ + 1) % total;
    if (this->battery_ == Battery::ABSENT && is_battery_register(r.addr))
      continue;
    return this->send_(read_frame(r.addr));
  }
  return false;
}

void DeltaBdi::start_opening_() {
  this->last_rx_ms_ = millis();
  this->set_timeout("open_serial", OPEN_SERIAL_DELAY_MS,
                    [this]() { this->send_(framed_request(FRAMED_SERIAL.cmd, FRAMED_SERIAL.sub)); });
  this->set_timeout("open_handshake", OPEN_HANDSHAKE_DELAY_MS, [this]() { this->send_(handshake_frame()); });
  this->set_timeout("open_done", OPEN_DONE_DELAY_MS, [this]() {
    Identity fresh;
    std::memcpy(fresh.model, this->identity_.model, sizeof(fresh.model));
    this->identity_ = fresh;
    this->fingerprint_known_ = false;
    this->identity_next_ = 0;
    this->identity_pending_ = true;
    this->bms_seen_ = 0;
#ifdef USE_DELTA_BDI_GRID_CODE
    this->grid_code_next_ = 0;
    this->grid_code_pending_ = true;
#endif
    this->link_up_ = true;
    ESP_LOGI(TAG, "Link open; polling");
  });
}

void DeltaBdi::reset_link_() {
  this->cancel_timeout("open_serial");
  this->cancel_timeout("open_handshake");
  this->cancel_timeout("open_done");
  this->link_up_ = false;
  this->stale_ = true;
#ifdef USE_DELTA_BDI_WRITES
  if (this->write_state_ != WriteState::IDLE && this->write_addr_ == REG_DS_SHUTDOWN) {
    this->cancel_timeout("write");
    ESP_LOGI(TAG, "Link dropped after the Dark Start Battery shutdown, as expected");
    this->write_state_ = WriteState::IDLE;
    this->publish_dark_start_down_();
  } else if (this->write_state_ != WriteState::IDLE) {
    this->cancel_timeout("write");
#ifdef USE_DELTA_BDI_DANGER
    if (this->write_action_ != nullptr) {
      ESP_LOGE(TAG, "Link dropped during Danger action '%s' at step %u of %u", this->write_action_->label,
               this->write_step_ + 1, this->write_action_->step_count);
      this->write_action_ = nullptr;
    }
#endif
    ESP_LOGW(TAG, "Link dropped during a write to register %u; check its value after reconnecting", this->write_addr_);
    this->publish_status_("Link dropped during %s; check its value after reconnecting",
                          control_name(this->write_addr_));
    this->write_state_ = WriteState::IDLE;
  }
#endif
  this->notify_handle_ = 0;
  this->write_handle_ = 0;
  this->reassembler_.reset();
#ifdef USE_BINARY_SENSOR
  PUBLISH_STATE(this->link_connected_binary_sensor_, false);
#endif
}

// Stale, not unavailable: values are held when replies stop. "Link connected" (a good reply within 30 s) and
// "data age" tell HA how stale they are.
void DeltaBdi::check_freshness_() {
  bool fresh = this->is_fresh();
#ifdef USE_SENSOR
  PUBLISH_STATE(this->data_age_sensor_, this->last_good_ms_ != 0 ? (millis() - this->last_good_ms_) / 1000.0f : NAN);
#endif
#ifdef USE_BINARY_SENSOR
  PUBLISH_STATE(this->link_connected_binary_sensor_, fresh);
#endif
  if (!fresh)
    this->stale_ = true;
}

void DeltaBdi::check_keepalive_() {
  if (!this->link_up_ || millis() - this->last_rx_ms_ < KEEPALIVE_AFTER_MS)
    return;
  this->last_rx_ms_ = millis();
  ESP_LOGD(TAG, "Keep-alive");
  this->send_(framed_request(FRAMED_KEEPALIVE.cmd, FRAMED_KEEPALIVE.sub));
}

void DeltaBdi::gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                                   esp_ble_gattc_cb_param_t *param) {
  switch (event) {
    case ESP_GATTC_DISCONNECT_EVT:
      this->reset_link_();
      this->node_state = espbt::ClientState::IDLE;
      break;
    case ESP_GATTC_SEARCH_CMPL_EVT: {
      auto service = espbt::ESPBTUUID::from_raw(SERVICE_UUID);
      auto *write_chr = this->parent_->get_characteristic(service, espbt::ESPBTUUID::from_raw(WRITE_CHAR_UUID));
      auto *notify_chr = this->parent_->get_characteristic(service, espbt::ESPBTUUID::from_raw(NOTIFY_CHAR_UUID));
      if (write_chr == nullptr || notify_chr == nullptr) {
        ESP_LOGE(TAG, "Delta service not found; is this a Delta BDI?");
        break;
      }
      this->write_handle_ = write_chr->handle;
      this->notify_handle_ = notify_chr->handle;
      esp_err_t err = this->parent_->register_for_notify(this->notify_handle_);
      if (err != ESP_OK)
        ESP_LOGW(TAG, "register_for_notify failed: %d", err);
      break;
    }
    case ESP_GATTC_REG_FOR_NOTIFY_EVT:
      if (param->reg_for_notify.handle != this->notify_handle_)
        break;
      if (param->reg_for_notify.status != ESP_GATT_OK) {
        ESP_LOGW(TAG, "Notify registration failed: %d", param->reg_for_notify.status);
        break;
      }
      this->node_state = espbt::ClientState::ESTABLISHED;
      this->start_opening_();
      break;
    case ESP_GATTC_NOTIFY_EVT: {
      if (param->notify.handle != this->notify_handle_)
        break;
      this->last_rx_ms_ = millis();
      ESP_LOGV(TAG, "rx %s", format_hex_pretty(param->notify.value, param->notify.value_len).c_str());
      Reply reply = this->reassembler_.feed(param->notify.value, param->notify.value_len);
      this->handle_reply_(reply);
      break;
    }
    default:
      break;
  }
}

void DeltaBdi::handle_reply_(const Reply &reply) {
#ifdef USE_DELTA_BDI_WRITES
  this->handle_write_reply_(reply);
#endif
  if (reply.kind == ReplyKind::READ || reply.kind == ReplyKind::FRAMED) {
    this->last_good_ms_ = millis();
    if (this->stale_) {
      this->stale_ = false;
#ifdef USE_BINARY_SENSOR
      PUBLISH_STATE(this->link_connected_binary_sensor_, true);
#endif
    }
  }
  switch (reply.kind) {
    case ReplyKind::READ:
      ESP_LOGD(TAG, "Register %u = %" PRIu32, reply.addr, reply.value);
      this->handle_read_(reply.addr, reply.value);
      break;
    case ReplyKind::FRAMED:
    case ReplyKind::FRAMED_NAK:
      this->handle_framed_(reply);
      break;
    case ReplyKind::WRITE_ACK:
      ESP_LOGD(TAG, "Write acknowledged: register %u = %" PRIu32, reply.addr, reply.value);
      break;
    case ReplyKind::EXCEPTION:
      ESP_LOGE(TAG, "Inverter refused function 0x%02X: exception %" PRIu32, reply.fn, reply.value);
      break;
    default:
      break;
  }
}

void DeltaBdi::set_fault_(FaultWord word, uint32_t bits) {
  if (bits != 0) {
    this->fault_words_ |= 1u << word;
  } else {
    this->fault_words_ &= ~(1u << word);
  }
#ifdef USE_BINARY_SENSOR
  PUBLISH_STATE(this->fault_binary_sensor_, this->fault_words_ != 0);
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *sensor = nullptr;
  switch (word) {
    case FAULT_POWER_STAGE:
      sensor = this->power_stage_fault_code_text_sensor_;
      break;
    case FAULT_GRID_SAFETY:
      sensor = this->grid_safety_fault_code_text_sensor_;
      break;
    case FAULT_ENERGY_MANAGEMENT:
      sensor = this->energy_management_fault_code_text_sensor_;
      break;
    case FAULT_SYSTEM:
      sensor = this->system_fault_code_text_sensor_;
      break;
    case FAULT_TRUCK_DC:
      sensor = this->truck_dc_converter_fault_code_text_sensor_;
      break;
    case FAULT_BACKUP_TRANSFER:
      sensor = this->backup_transfer_fault_code_text_sensor_;
      break;
    case FAULT_BATTERY:
      sensor = this->battery_fault_code_text_sensor_;
      break;
  }
  if (sensor != nullptr) {
    char buf[12];
    snprintf(buf, sizeof(buf), "%" PRIu32, bits);
    sensor->publish_state(buf);
  }
#endif
}

void DeltaBdi::update_grid_status_() {
  if (!this->have_whb_)
    return;
  GridStatus status = grid_status(this->whb_, this->grid_w_, this->truck_w_, this->truck_decivolts_);
  if (status == this->grid_status_ && this->grid_status_known_)
    return;
  this->grid_status_ = status;
  this->grid_status_known_ = true;
  ESP_LOGI(TAG, "Grid status: %s", grid_status_name(status));
#ifdef USE_TEXT_SENSOR
  PUBLISH_STATE(this->grid_status_text_sensor_, grid_status_name(status));
#endif
}

#ifdef USE_TEXT_SENSOR
void DeltaBdi::publish_fault_text_(text_sensor::TextSensor *sensor, const char *const *names, uint32_t bits) {
  if (sensor == nullptr)
    return;
  char buf[256];
  format_fault_bits(names, bits, buf, sizeof(buf));
  sensor->publish_state(buf);
}

void DeltaBdi::publish_code_text_(text_sensor::TextSensor *sensor, const char *name, uint32_t code) {
  if (sensor == nullptr)
    return;
  char buf[48];
  if (name != nullptr) {
    snprintf(buf, sizeof(buf), "%s", name);
  } else {
    snprintf(buf, sizeof(buf), "Code %" PRIu32, code);
  }
  sensor->publish_state(buf);
}
#endif

void DeltaBdi::observe_unidentified_(size_t index, uint16_t addr, uint32_t value) {
  if (!this->unidentified_seen_[index]) {
    ESP_LOGI(TAG, "Unidentified register %u = %" PRIu32, addr, value);
  } else if (value != this->unidentified_last_[index]) {
    ESP_LOGW(TAG, "Unidentified register %u changed: %" PRIu32 " (0x%08" PRIX32 ") -> %" PRIu32 " (0x%08" PRIX32 ")",
             addr, this->unidentified_last_[index], this->unidentified_last_[index], value, value);
  }
  this->unidentified_seen_[index] = true;
  this->unidentified_last_[index] = value;
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *sensors[] = {this->unidentified_40390_text_sensor_, this->unidentified_40392_text_sensor_,
                                        this->unidentified_40396_text_sensor_};
  if (sensors[index] != nullptr) {
    char buf[12];
    snprintf(buf, sizeof(buf), "%" PRIu32, value);
    sensors[index]->publish_state(buf);
  }
#endif
}

void DeltaBdi::handle_read_(uint16_t addr, uint32_t value) {
#ifdef USE_DELTA_BDI_DANGER
  this->watch_value_(addr, value);
#endif
  if (addr == REG_UTILITY_CODE)
    this->utility_code_ = int32_t(value);
#ifdef USE_DELTA_BDI_GRID_CODE
  if (this->handle_grid_code_read_(addr, value))
    return;
#endif
  auto s16 = static_cast<int16_t>(value & 0xFFFF);
  switch (addr) {
#ifdef USE_SENSOR
    case REG_GRID_POWER:
      PUBLISH_STATE(this->grid_power_sensor_, s16);
      break;
    case REG_SOLAR_POWER:
      PUBLISH_STATE(this->solar_power_sensor_, s16);
      break;
    case REG_LOAD_POWER:
      PUBLISH_STATE(this->load_power_sensor_, value);
      break;
    case REG_GRID_FREQUENCY:
      PUBLISH_STATE(this->grid_frequency_sensor_, value / 100.0f);
      break;
    case REG_TRUCK_DC_VOLTAGE:
      PUBLISH_STATE(this->truck_dc_voltage_sensor_, s16 == NOT_AVAILABLE ? NAN : s16 / 10.0f);
      break;
    case REG_TRUCK_DC_CURRENT:
      PUBLISH_STATE(this->truck_dc_current_sensor_, s16 == NOT_AVAILABLE ? NAN : s16 / 10.0f);
      break;
    case REG_TRUCK_DC_POWER:
      PUBLISH_STATE(this->truck_dc_power_sensor_, s16 == NOT_AVAILABLE ? NAN : static_cast<float>(s16));
      break;
    case REG_BATTERY_STATUS:
      PUBLISH_STATE(this->battery_status_code_sensor_, value);
      break;
    case REG_BATTERY_CHARGE_POWER:
      PUBLISH_STATE(this->battery_charge_power_sensor_, s16);
      break;
    case REG_BATTERY_DISCHARGE_POWER:
      PUBLISH_STATE(this->battery_discharge_power_sensor_, s16);
      break;
    case REG_BATTERY_SOC:
      PUBLISH_STATE(this->battery_level_sensor_, value);
      break;
    case REG_BATTERY_SOH:
      PUBLISH_STATE(this->battery_health_sensor_, value);
      break;
    case REG_DARK_START_VOLTAGE:
      PUBLISH_STATE(this->dark_start_battery_voltage_sensor_, value / 1000.0f);
      break;
    case REG_INVERTER_STATE:
      PUBLISH_STATE(this->inverter_state_code_sensor_, value);
      break;
    case REG_OP_STATE:
      PUBLISH_STATE(this->op_state_code_sensor_, value);
      break;
    case REG_GRID_PRESENCE:
      PUBLISH_STATE(this->grid_presence_code_sensor_, value);
      break;
#endif
#ifdef USE_BINARY_SENSOR
    case REG_SOLAR_METER_STATUS:
      PUBLISH_STATE(this->solar_meter_online_binary_sensor_, value == 1);
      break;
    case REG_GRID_METER_STATUS:
      PUBLISH_STATE(this->grid_meter_online_binary_sensor_, value == 1);
      break;
    case REG_CLOUD_STATE:
      PUBLISH_STATE(this->cloud_connected_binary_sensor_, (value & CLOUD_CONNECTED) != 0);
      break;
#endif
#ifdef USE_TEXT_SENSOR
    case REG_RUNNING_MODE:
      this->publish_code_text_(this->running_mode_text_sensor_, running_mode_name(value), value);
      break;
    case REG_BATTERY_STATE:
      this->publish_code_text_(this->battery_state_text_sensor_, battery_state_name(value), value);
      break;
    case REG_UTILITY_CODE:
      this->publish_code_text_(this->grid_profile_text_sensor_, utility_code_name(value), value);
      break;
#endif
    case REG_UNIDENTIFIED_40390:
      this->observe_unidentified_(0, addr, value);
      break;
    case REG_UNIDENTIFIED_40392:
      this->observe_unidentified_(1, addr, value);
      break;
    case REG_UNIDENTIFIED_40396:
      this->observe_unidentified_(2, addr, value);
      break;
    default:
      break;
  }
  switch (addr) {
    case REG_GRID_POWER:
      this->grid_w_ = s16;
      this->update_grid_status_();
      break;
    case REG_TRUCK_DC_POWER:
      this->truck_w_ = s16;
      this->update_grid_status_();
      break;
    case REG_TRUCK_DC_VOLTAGE:
      this->truck_decivolts_ = s16;
      this->update_grid_status_();
      break;
    case REG_BATTERY_FAULTS:
      this->set_fault_(FAULT_BATTERY, value);
#ifdef USE_TEXT_SENSOR
      this->publish_fault_text_(this->battery_faults_text_sensor_, FAULT_NAMES_BATTERY, value);
#endif
      break;
    case REG_D2D_FAULTS:
      this->set_fault_(FAULT_TRUCK_DC, value);
#ifdef USE_TEXT_SENSOR
      this->publish_fault_text_(this->truck_dc_converter_faults_text_sensor_, FAULT_NAMES_TRUCK_DC, value);
#endif
      break;
    case REG_D2D_VERSION: {
      char v[VERSION_LEN];
      format_d2d_version(value, v, sizeof(v));
      this->set_identity_field_(this->identity_.d2d, v);
#ifdef USE_TEXT_SENSOR
      PUBLISH_STATE(this->d2d_version_text_sensor_, v);
#endif
      break;
    }
    case REG_WHB_VERSION: {
      char v[VERSION_LEN];
      format_whb_version(value, v, sizeof(v));
      this->set_identity_field_(this->identity_.whb, v);
#ifdef USE_TEXT_SENSOR
      PUBLISH_STATE(this->whb_version_text_sensor_, v);
#endif
      break;
    }
    case REG_GRID_TIED_ONLY:
      if (value > 1) {
        ESP_LOGW(TAG, "Unexpected installation type %" PRIu32, value);
        break;
      }
      this->identity_.grid_tie = value == 1 ? GridTie::GRID_TIED_ONLY : GridTie::BACKUP_READY;
#ifdef USE_TEXT_SENSOR
      PUBLISH_STATE(this->installation_type_text_sensor_, grid_tie_name(this->identity_.grid_tie));
#endif
      this->update_fingerprint_();
      break;
    case REG_BUSBAR_CAPACITY:
#ifdef USE_SENSOR
      PUBLISH_STATE(this->busbar_rating_sensor_, value);
#endif
      break;
    case REG_BMS1_VERSION:
      this->update_battery_(0, value);
      break;
    case REG_BMS2_VERSION:
      this->update_battery_(1, value);
      break;
#ifdef USE_DELTA_BDI_CAUTION
    case REG_OPERATING_MODE:
    case REG_BACKUP_RESERVE:
    case REG_PROTECTION_LIMIT:
    case REG_EXPORT_LIMIT:
    case REG_MAX_CHARGE_RATE:
    case REG_MAX_DISCHARGE_RATE:
    case REG_SELF_CONSUMPTION_START:
    case REG_SELF_CONSUMPTION_END:
    case REG_EMS_ENABLE:
    case REG_SYSTEM_SLEEP:
    case REG_SLEEP_SAVED:
    case REG_SOLAR_ONLY:
    case REG_DS_CHARGE_STATE:
      this->publish_control_(addr, value);
      break;
#endif

    case REG_WHB_STATUS:
      this->whb_ = value;
      this->have_whb_ = true;
      this->update_grid_status_();
      this->set_fault_(FAULT_BACKUP_TRANSFER, value & WHB_FAULT_MASK);
#ifdef USE_TEXT_SENSOR
      this->publish_fault_text_(this->backup_transfer_faults_text_sensor_, FAULT_NAMES_BACKUP_TRANSFER,
                                value & WHB_FAULT_MASK);
#endif
#ifdef USE_BINARY_SENSOR
      PUBLISH_STATE(this->grid_present_binary_sensor_, (value & WHB_GRID_PRESENT) != 0);
      PUBLISH_STATE(this->grid_relay_closed_binary_sensor_, (value & WHB_GRID_RELAY_CLOSED) != 0);
#endif
      break;
    default:
      break;
  }
}

// The E4_BDI (2026-11 firmware) refuses the power-stage (121/2) and grid-safety (121/3) fault reads the app polls,
// replying with a NAK (negative acknowledgement). Publish "Not reported by inverter" rather than guess "None".
void DeltaBdi::handle_framed_(const Reply &reply) {
  if (reply.fn == FRAMED_SERIAL.cmd && reply.sub == FRAMED_SERIAL.sub) {
    char serial[SERIAL_LEN];
    if (reply.kind == ReplyKind::FRAMED && format_serial(reply.data, reply.data_len, serial, sizeof(serial))) {
      ESP_LOGD(TAG, "Serial number: %s", serial);
#ifdef USE_TEXT_SENSOR
      PUBLISH_STATE(this->serial_number_text_sensor_, serial);
#endif
    }
    return;
  }
  for (size_t i = 0; i < FRAMED_IDENTITY_READS_COUNT; i++) {
    if (FRAMED_IDENTITY_READS[i].cmd == reply.fn && FRAMED_IDENTITY_READS[i].sub == reply.sub) {
      this->handle_identity_framed_(reply);
      return;
    }
  }
#ifdef USE_DELTA_BDI_GRID_CODE
  if (reply.fn == FRAMED_GRID_VOLTAGE.cmd && reply.sub == FRAMED_GRID_VOLTAGE.sub) {
#ifdef USE_SENSOR
    if (reply.kind == ReplyKind::FRAMED)
      PUBLISH_STATE(this->grid_nominal_voltage_sensor_, decode_grid_voltage(reply.data, reply.data_len));
#endif
    return;
  }
#endif
  struct Map {
    FramedSpec spec;
    FaultWord word;
    const char *const *names;
  };
  static const Map MAP[] = {
      {FRAMED_POWER_FAULTS, FAULT_POWER_STAGE, FAULT_NAMES_POWER_STAGE},
      {FRAMED_SAFETY_FAULTS, FAULT_GRID_SAFETY, FAULT_NAMES_GRID_SAFETY},
      {FRAMED_EMS_FAULTS, FAULT_ENERGY_MANAGEMENT, FAULT_NAMES_ENERGY_MANAGEMENT},
      {FRAMED_SYSTEM_FAULTS, FAULT_SYSTEM, FAULT_NAMES_SYSTEM},
  };
  for (const auto &m : MAP) {
    if (m.spec.cmd != reply.fn || m.spec.sub != reply.sub)
      continue;
#ifdef USE_TEXT_SENSOR
    text_sensor::TextSensor *sensor = nullptr;
    switch (m.word) {
      case FAULT_POWER_STAGE:
        sensor = this->power_stage_faults_text_sensor_;
        break;
      case FAULT_GRID_SAFETY:
        sensor = this->grid_safety_faults_text_sensor_;
        break;
      case FAULT_ENERGY_MANAGEMENT:
        sensor = this->energy_management_faults_text_sensor_;
        break;
      case FAULT_SYSTEM:
        sensor = this->system_faults_text_sensor_;
        break;
      default:
        break;
    }
#endif
    if (reply.kind == ReplyKind::FRAMED_NAK) {
      ESP_LOGD(TAG, "Framed read %u/%u not reported by this inverter", reply.fn, reply.sub);
#ifdef USE_TEXT_SENSOR
      PUBLISH_STATE(sensor, "Not reported by inverter");
#endif
      return;
    }
    this->set_fault_(m.word, reply.value);
#ifdef USE_TEXT_SENSOR
    this->publish_fault_text_(sensor, m.names, reply.value);
#endif
    return;
  }
  ESP_LOGD(TAG, "Framed read %u/%u = 0x%" PRIX32, reply.fn, reply.sub, reply.value);
}

void DeltaBdi::handle_identity_framed_(const Reply &reply) {
  char v[VERSION_LEN];
  if (reply.kind == ReplyKind::FRAMED_NAK) {
    std::snprintf(v, sizeof(v), "N/A");
  } else if (!format_framed_version(reply.data, reply.data_len, v, sizeof(v))) {
    ESP_LOGW(TAG, "Short version reply for %u/%u", reply.fn, reply.sub);
    return;
  }
  if (reply.fn == FRAMED_SYSTEM_VERSION.cmd && reply.sub == FRAMED_SYSTEM_VERSION.sub) {
    this->set_identity_field_(this->identity_.system, v);
#ifdef USE_TEXT_SENSOR
    PUBLISH_STATE(this->system_version_text_sensor_, v);
#endif
  } else if (reply.fn == FRAMED_POWER_VERSION.cmd && reply.sub == FRAMED_POWER_VERSION.sub) {
    this->set_identity_field_(this->identity_.power, v);
#ifdef USE_TEXT_SENSOR
    PUBLISH_STATE(this->power_version_text_sensor_, v);
#endif
  } else if (reply.fn == FRAMED_SAFETY_VERSION.cmd && reply.sub == FRAMED_SAFETY_VERSION.sub) {
    this->set_identity_field_(this->identity_.safety, v);
#ifdef USE_TEXT_SENSOR
    PUBLISH_STATE(this->safety_version_text_sensor_, v);
#endif
  }
}

void DeltaBdi::set_identity_field_(char *field, const char *value) {
  std::snprintf(field, VERSION_LEN, "%s", value);
  this->update_fingerprint_();
}

void DeltaBdi::update_battery_(size_t index, uint32_t version) {
  uint8_t bit = 1u << index;
  this->bms_seen_ |= bit;
  if (bms_present(version)) {
    this->bms_present_ |= bit;
  } else {
    this->bms_present_ &= ~bit;
  }
  if (this->bms_seen_ != 0x03)
    return;
  Battery now = this->bms_present_ != 0 ? Battery::PRESENT : Battery::ABSENT;
  if (now == this->battery_)
    return;
  this->battery_ = now;
  ESP_LOGI(TAG, now == Battery::PRESENT ? "Battery reported; polling battery registers"
                                        : "No battery reported; battery registers not polled");
#ifdef USE_BINARY_SENSOR
  PUBLISH_STATE(this->battery_installed_binary_sensor_, now == Battery::PRESENT);
#endif
}

void DeltaBdi::update_fingerprint_() {
  char fp[FINGERPRINT_LEN];
  if (format_fingerprint(this->identity_, fp, sizeof(fp)) == 0)
    return;
  bool known = is_known_fingerprint(fp);
  bool first = this->fingerprint_[0] == '\0';
  bool changed = !first && std::strcmp(fp, this->fingerprint_) != 0;
  this->fingerprint_known_ = known;
  if (!first && !changed)
    return;
  std::memcpy(this->fingerprint_, fp, sizeof(fp));
  if (changed) {
    ESP_LOGW(TAG, "Inverter fingerprint changed (firmware update?): %s; writes %s", fp,
             known ? "allowed" : "locked until this fingerprint is verified");
  } else {
    ESP_LOGI(TAG, "Inverter fingerprint: %s (%s)", fp, known ? "verified" : "not verified; writes locked");
  }
#ifdef USE_TEXT_SENSOR
  PUBLISH_STATE(this->fingerprint_text_sensor_, fp);
#endif
}

bool DeltaBdi::is_own_advert(const ble_device_base::ESPBTDevice &device, const char *model) {
  if (this->parent_ == nullptr || device.address_uint64() != this->parent_->get_address())
    return false;
  if (std::strcmp(this->identity_.model, model) != 0) {
    std::snprintf(this->identity_.model, sizeof(this->identity_.model), "%s", model);
    ESP_LOGD(TAG, "Advertised as %s, RSSI %d dBm", device.get_name().c_str(), device.get_rssi());
#ifdef USE_TEXT_SENSOR
    PUBLISH_STATE(this->model_text_sensor_, model);
#endif
    this->update_fingerprint_();
  }
  return true;
}

#ifdef USE_DELTA_BDI_CAUTION
static int control_index(uint16_t addr) {
  for (size_t i = 0; i < CONTROL_READS_COUNT; i++) {
    if (CONTROL_READS[i].addr == addr)
      return int(i);
  }
  return -1;
}

void DeltaBdi::request_write(uint16_t addr, int32_t value) {
  uint32_t now = millis();
  WriteGate gate;
  gate.verified = this->writes_allowed();
  gate.fresh = this->is_fresh();
  gate.armed = this->acknowledge_.armed(now);
  gate.busy = this->write_state_ != WriteState::IDLE;
  gate.grid_connected = this->grid_connected_();
  uint32_t ems = 0;
  gate.ems_known = this->control_value_(REG_EMS_ENABLE, &ems);
  gate.ems_enabled = ems == 1;
  gate.grid_tied_only = this->identity_.grid_tie == GridTie::GRID_TIED_ONLY;
  gate.ds_known = this->control_value_(REG_DS_CHARGE_STATE, &gate.ds_charge_state);
  Refusal refusal = check_write(gate, addr, value);
  if (refusal != Refusal::NONE) {
    ESP_LOGW(TAG, "Write refused: register %u = %" PRId32 ": %s", addr, value, refusal_reason(refusal));
    this->publish_status_("Refused: %s: %s", control_name(addr), refusal_reason(refusal));
    this->republish_control(addr);
    return;
  }
  if (addr != REG_DS_SHUTDOWN) {
    this->acknowledge_.consume(now);
    this->publish_acknowledge_(false);
  } else {
    ESP_LOGW(TAG, "Shutting down the Dark Start Battery: the inverter will power down and the link will drop");
    this->dark_start_reported_ = false;
  }
  ESP_LOGI(TAG, "Writing register %u = %" PRId32, addr, value);
  this->publish_status_("Writing: %s = %" PRId32, control_name(addr), value);
  this->queue_write_(write_frame(addr, value), addr, value, false);
}

void DeltaBdi::publish_control_(uint16_t addr, uint32_t value) {
  int index = control_index(addr);
  if (index < 0)
    return;
  this->control_values_[index] = value;
  this->control_seen_ |= 1u << index;
  auto s16 = static_cast<int16_t>(value & 0xFFFF);
#ifdef USE_SELECT
  if (addr == REG_OPERATING_MODE && this->operating_mode_select_ != nullptr) {
    const char *name = operating_mode_name(value);
    this->operating_mode_select_->publish_state(name != nullptr ? name : "Other");
  }
#endif
#ifdef USE_NUMBER
  for (size_t i = 0; i < this->number_count_; i++) {
    if (this->numbers_[i]->get_register() == addr)
      this->numbers_[i]->publish_state(s16);
  }
#endif
#ifdef USE_DATETIME_TIME
  for (size_t i = 0; i < this->time_count_; i++) {
    if (this->times_[i]->get_register() == addr)
      this->times_[i]->publish_time((value >> 8) & 0xFF, value & 0xFF);
  }
#endif
  if (addr == REG_EMS_ENABLE || addr == REG_SYSTEM_SLEEP || addr == REG_SLEEP_SAVED || addr == REG_SOLAR_ONLY)
    this->publish_switches_();
}

bool DeltaBdi::control_value_(uint16_t addr, uint32_t *value) const {
  int index = control_index(addr);
  if (index < 0 || !(this->control_seen_ & (1u << index)))
    return false;
  *value = this->control_values_[index];
  return true;
}

void DeltaBdi::publish_switches_() {
#ifdef USE_SWITCH
  uint32_t ems = 0;
  uint32_t v = 0;
  if (this->sleep_mode_switch_ != nullptr && this->control_value_(REG_EMS_ENABLE, &ems)) {
    if (ems == 1 && this->control_value_(REG_SYSTEM_SLEEP, &v)) {
      this->sleep_mode_switch_->publish_state(v == 1);
    } else if (ems != 1 && this->control_value_(REG_SLEEP_SAVED, &v)) {
      this->sleep_mode_switch_->publish_state(v == 0);
    }
  }
  if (this->solar_only_switch_ != nullptr && this->control_value_(REG_SOLAR_ONLY, &v))
    this->solar_only_switch_->publish_state(v == 1);
#endif
}

void DeltaBdi::request_sleep(bool asleep) {
  uint32_t ems = 0;
  if (!this->control_value_(REG_EMS_ENABLE, &ems)) {
    ESP_LOGW(TAG, "Write refused: sleep mode: %s", refusal_reason(Refusal::EMS_UNKNOWN));
    this->publish_status_("Refused: sleep mode: %s", refusal_reason(Refusal::EMS_UNKNOWN));
    this->publish_switches_();
    return;
  }
  uint16_t addr = 0;
  int32_t value = 0;
  sleep_register(ems == 1, asleep, &addr, &value);
  this->request_write(addr, value);
}

void DeltaBdi::republish_control(uint16_t addr) {
  int index = control_index(addr);
  if (index >= 0 && (this->control_seen_ & (1u << index)))
    this->publish_control_(addr, this->control_values_[index]);
}

void DeltaBdi::set_acknowledge(bool on) {
  if (on) {
    this->acknowledge_.arm(millis());
    ESP_LOGI(TAG, "Acknowledge risk on: one write allowed in the next 60 s");
  } else {
    this->acknowledge_.disarm();
  }
  this->publish_acknowledge_(on);
}

void DeltaBdi::check_acknowledge_() {
  if (this->acknowledge_on_ && !this->acknowledge_.armed(millis())) {
    ESP_LOGI(TAG, "Acknowledge risk expired");
    this->acknowledge_.disarm();
    this->publish_acknowledge_(false);
  }
}

void DeltaBdi::publish_acknowledge_(bool on) {
  this->acknowledge_on_ = on;
#ifdef USE_SWITCH
  if (this->acknowledge_risk_switch_ != nullptr)
    this->acknowledge_risk_switch_->publish_state(on);
#endif
}
#endif

#ifdef USE_DELTA_BDI_WRITES
void DeltaBdi::queue_write_(const Frame &frame, uint16_t addr, int32_t value, bool danger) {
#ifdef USE_DELTA_BDI_DANGER
  this->write_action_ = nullptr;
#endif
  this->write_frame_buf_ = frame;
  this->write_addr_ = addr;
  this->write_value_ = value;
  this->write_is_danger_ = danger;
  this->write_state_ = WriteState::QUEUED;
}

// Controls need the grid Connected (Dark Start Battery shutdown excepted): never while islanding, starting backup or
// reconnecting, so nothing changes during an outage.
bool DeltaBdi::grid_connected_() const {
  return this->grid_status_known_ &&
         (this->grid_status_ == GridStatus::CONNECTED || this->grid_status_ == GridStatus::EXPORTING);
}

void DeltaBdi::publish_status_(const char *format, ...) {
#ifdef USE_TEXT_SENSOR
  if (this->control_status_text_sensor_ == nullptr)
    return;
  char buf[256];
  va_list args;
  va_start(args, format);
  std::vsnprintf(buf, sizeof(buf), format, args);
  va_end(args);
  this->control_status_text_sensor_->publish_state(buf);
#endif
}

// Dark Start Battery shutdown can't be read back (the app never reads 40412), and the inverter is expected to drop
// the link as it powers down. The log says so instead of reporting a failure.
void DeltaBdi::publish_dark_start_down_() {
  if (this->dark_start_reported_)
    return;
  this->dark_start_reported_ = true;
#ifdef USE_TIME
  if (this->clock_ != nullptr) {
    ESPTime now = this->clock_->now();
    if (now.is_valid()) {
      char when[24];
      now.strftime(when, sizeof(when), "%Y-%m-%d %H:%M");
      ESP_LOGW(TAG, "Dark Start Battery shut down at %s", when);
      this->publish_status_("Dark Start Battery shut down at %s. To reboot, re-apply mains power.", when);
#if defined(USE_SENSOR) && defined(USE_DELTA_BDI_CAUTION)
      PUBLISH_STATE(this->dark_start_shutdown_sensor_, static_cast<float>(now.timestamp));
#endif
      return;
    }
  }
#endif
  ESP_LOGW(TAG, "Dark Start Battery shut down (no time source configured)");
  this->publish_status_("Dark Start Battery shut down. To reboot, re-apply mains power.");
}

void DeltaBdi::check_writes_() {
  uint32_t left = 0;
#ifdef USE_DELTA_BDI_CAUTION
  this->check_acknowledge_();
  left = this->acknowledge_.seconds_left(millis());
#endif
#ifdef USE_DELTA_BDI_DANGER
  if (this->challenge_.pending() && !this->challenge_.active(millis())) {
    ESP_LOGW(TAG, "Danger confirmation expired; action cancelled");
    this->challenge_.clear();
    this->end_danger_("Expired: choose the action again");
  }
  left = std::max(left, this->challenge_.seconds_left(millis()));
#endif
#ifdef USE_SENSOR
  if (this->gate_time_left_sensor_ != nullptr &&
      (!this->gate_time_left_sensor_->has_state() || this->gate_time_left_sensor_->state != static_cast<float>(left)))
    this->gate_time_left_sensor_->publish_state(left);
#endif
}

// A write and its read-back go one request at a time. Polling pauses while either waits for its reply.
bool DeltaBdi::send_write_step_() {
  switch (this->write_state_) {
    case WriteState::QUEUED:
      this->write_state_ = WriteState::AWAIT_ACK;
      this->set_timeout("write", WRITE_TIMEOUT_MS, [this]() {
#ifdef USE_DELTA_BDI_DANGER
        if (this->write_action_ != nullptr) {
          this->abort_danger_("no reply");
          return;
        }
#endif
        if (this->write_addr_ == REG_DS_SHUTDOWN) {
          ESP_LOGI(TAG, "No reply to the Dark Start Battery shutdown; expected if the inverter is powering down");
          this->write_state_ = WriteState::IDLE;
          this->publish_dark_start_down_();
          return;
        }
        ESP_LOGW(TAG, "No reply to the write of register %u; reading it back", this->write_addr_);
        this->publish_status_("No reply: %s; reading it back", control_name(this->write_addr_));
        this->write_state_ = WriteState::READBACK;
      });
      if (!this->send_(this->write_frame_buf_)) {
        this->cancel_timeout("write");
        ESP_LOGW(TAG, "Write of register %u was not sent", this->write_addr_);
        this->write_state_ = WriteState::IDLE;
      }
      return true;
    case WriteState::READBACK:
      this->write_state_ = WriteState::AWAIT_READBACK;
      this->set_timeout("write", WRITE_TIMEOUT_MS, [this]() {
#ifdef USE_DELTA_BDI_DANGER
        this->write_action_ = nullptr;
#endif
        ESP_LOGW(TAG, "No read-back of register %u; check its value", this->write_addr_);
        this->publish_status_("No read-back: %s; check its value", control_name(this->write_addr_));
        this->write_state_ = WriteState::IDLE;
      });
      this->send_(read_frame(this->write_addr_));
      return true;
    case WriteState::AWAIT_ACK:
    case WriteState::AWAIT_READBACK:
      return true;
    default:
      return false;
  }
}

void DeltaBdi::handle_write_reply_(const Reply &reply) {
#ifdef USE_DELTA_BDI_DANGER
  if (this->write_state_ == WriteState::AWAIT_ACK && this->write_action_ != nullptr) {
    const DangerStep &step = this->write_action_->steps[this->write_step_];
    if (step_acknowledged(step, reply)) {
      this->cancel_timeout("write");
      if (++this->write_step_ < this->write_action_->step_count) {
        this->write_frame_buf_ = danger_step_frame(*this->write_action_, this->write_step_);
        this->write_state_ = WriteState::QUEUED;
      } else {
        this->write_state_ = WriteState::READBACK;
      }
    } else if (step_rejected(step, reply)) {
      this->cancel_timeout("write");
      this->abort_danger_("the inverter refused it");
    }
    return;
  }
#endif
  if (this->write_state_ == WriteState::AWAIT_ACK) {
    if (reply.kind == ReplyKind::WRITE_ACK && reply.addr == this->write_addr_) {
      this->cancel_timeout("write");
      if (this->write_addr_ == REG_DS_SHUTDOWN) {
        ESP_LOGI(TAG, "Dark Start Battery shutdown accepted; wait about a minute, then check all LEDs are off");
        this->write_state_ = WriteState::IDLE;
        this->publish_dark_start_down_();
        return;
      }
      this->write_state_ = WriteState::READBACK;
    } else if (reply.kind == ReplyKind::EXCEPTION) {
      this->cancel_timeout("write");
      ESP_LOGE(TAG, "Inverter refused the write of register %u: exception %" PRIu32, this->write_addr_, reply.value);
      this->publish_status_("Inverter refused: %s (exception %" PRIu32 ")", control_name(this->write_addr_),
                            reply.value);
      this->write_state_ = WriteState::READBACK;
    }
  } else if (this->write_state_ == WriteState::AWAIT_READBACK && reply.kind == ReplyKind::READ &&
             reply.addr == this->write_addr_) {
    this->cancel_timeout("write");
    this->write_state_ = WriteState::IDLE;
    bool wide = reply.addr == REG_OPERATING_MODE;
    uint32_t want =
        wide ? static_cast<uint32_t>(this->write_value_) : static_cast<uint32_t>(this->write_value_) & 0xFFFF;
    uint32_t got = wide ? reply.value : reply.value & 0xFFFF;
#ifdef USE_DELTA_BDI_DANGER
    const DangerAction *action = this->write_action_;
    this->write_action_ = nullptr;
    if (action != nullptr) {
      if (got == want) {
        ESP_LOGW(TAG, "Danger action '%s' confirmed: register %u = %" PRIu32, action->label, reply.addr, got);
        this->publish_status_("Confirmed: %s", action->label);
      } else {
        ESP_LOGE(TAG, "Danger action '%s' not confirmed: register %u reads %" PRIu32 ", expected %" PRIu32,
                 action->label, reply.addr, got, want);
        this->publish_status_("Not confirmed: %s (reads %" PRIu32 ", expected %" PRIu32 ")", action->label, got, want);
      }
      return;
    }
#endif
    auto shown_got = wide ? static_cast<int32_t>(got) : static_cast<int16_t>(got);
    auto shown_want = wide ? static_cast<int32_t>(want) : static_cast<int16_t>(want);
    if (got == want) {
      ESP_LOGI(TAG, "Write confirmed: register %u = %" PRId32, reply.addr, shown_got);
      this->publish_status_("Confirmed: %s = %" PRId32, control_name(reply.addr), shown_got);
    } else {
      ESP_LOGE(TAG, "Write not confirmed: register %u reads %" PRId32 ", expected %" PRId32, reply.addr, shown_got,
               shown_want);
      this->publish_status_("Not confirmed: %s reads %" PRId32 ", expected %" PRId32, control_name(reply.addr),
                            shown_got, shown_want);
    }
  }
}
#endif

#ifdef USE_DELTA_BDI_DANGER
DangerGate DeltaBdi::danger_gate_() const {
  DangerGate gate;
  gate.verified = this->writes_allowed();
  gate.fresh = this->is_fresh();
  gate.grid_connected = this->grid_connected_();
  gate.busy = this->write_state_ != WriteState::IDLE;
  return gate;
}

void DeltaBdi::publish_danger_prompt_(const char *prompt) {
#ifdef USE_TEXT_SENSOR
  PUBLISH_STATE(this->danger_prompt_text_sensor_, prompt);
#endif
}

void DeltaBdi::end_danger_(const char *prompt) {
  this->publish_danger_prompt_(prompt);
#ifdef USE_SELECT
  if (this->danger_action_select_ != nullptr)
    this->danger_action_select_->publish_state(size_t(0));
#endif
#ifdef USE_TEXT
  if (this->danger_confirm_text_ != nullptr)
    this->danger_confirm_text_->publish_state("");
#endif
}

// Choose an action, then type the code shown within 60 s. The conditions are checked again at confirmation, then one
// write is sent and read back.
void DeltaBdi::danger_select(const char *label) {
  this->challenge_.clear();
  const DangerAction *action = find_danger_action(label);
  if (action == nullptr) {
    this->end_danger_("");
    return;
  }
  Refusal refusal = check_danger(this->danger_gate_());
  char prompt[DANGER_PROMPT_LEN + 8];
  if (refusal != Refusal::NONE) {
    ESP_LOGW(TAG, "Danger action '%s' refused: %s", label, refusal_reason(refusal));
    this->publish_status_("Refused: %s: %s", label, refusal_reason(refusal));
    std::snprintf(prompt, sizeof(prompt), "Refused: %s", refusal_reason(refusal));
    this->end_danger_(prompt);
    return;
  }
  this->challenge_.issue(action, uint16_t(1000 + random_uint32() % 9000), millis());
  char want[DANGER_PROMPT_LEN];
  this->challenge_.expected(want, sizeof(want));
  std::snprintf(prompt, sizeof(prompt), "Type: %s", want);
  this->publish_danger_prompt_(prompt);
#ifdef USE_SELECT
  if (this->danger_action_select_ != nullptr)
    this->danger_action_select_->publish_state(label);
#endif
  ESP_LOGW(TAG, "Danger action '%s' armed: type the code shown within 60 s", label);
}

void DeltaBdi::danger_confirm(const std::string &typed) {
  const DangerAction *action = nullptr;
  ChallengeResult result = this->challenge_.confirm(typed.c_str(), millis(), &action);
  switch (result) {
    case ChallengeResult::NO_CHALLENGE:
      ESP_LOGW(TAG, "Danger confirmation ignored: no action armed");
      this->end_danger_("");
      return;
    case ChallengeResult::EXPIRED:
      ESP_LOGW(TAG, "Danger confirmation too late; action cancelled");
      this->end_danger_("Expired: choose the action again");
      return;
    case ChallengeResult::MISMATCH:
      ESP_LOGW(TAG, "Danger confirmation did not match; action cancelled");
      this->end_danger_("Did not match: choose the action again");
      return;
    default:
      break;
  }
  Refusal refusal = check_danger(this->danger_gate_());
#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
  if (refusal == Refusal::NONE && action == &this->trip_action_.action && this->utility_code_ != TRIP_TIME_UTILITY_CODE)
    refusal = Refusal::WRONG_UTILITY_CODE;
#endif
  if (refusal != Refusal::NONE) {
    ESP_LOGW(TAG, "Danger action '%s' refused at confirmation: %s", action->label, refusal_reason(refusal));
    this->publish_status_("Refused: %s: %s", action->label, refusal_reason(refusal));
    char prompt[DANGER_PROMPT_LEN + 8];
    std::snprintf(prompt, sizeof(prompt), "Refused: %s", refusal_reason(refusal));
    this->end_danger_(prompt);
    return;
  }
  char before[12] = "unknown";
  uint32_t current = 0;
  if (this->watched_value_(action->check_addr, &current))
    std::snprintf(before, sizeof(before), "%" PRIu32, current);
  ESP_LOGW(TAG, "Danger action '%s': %u step(s); register %u from %s to %u", action->label, action->step_count,
           action->check_addr, before, action->check_value);
  this->publish_status_("Writing: %s", action->label);
  this->queue_danger_(action);
  this->end_danger_("Sent: see the log for the read-back");
}

void DeltaBdi::queue_danger_(const DangerAction *action) {
  this->write_action_ = action;
  this->write_step_ = 0;
  this->write_frame_buf_ = danger_step_frame(*action, 0);
  this->write_addr_ = action->check_addr;
  this->write_value_ = action->check_value;
  this->write_is_danger_ = true;
  this->write_state_ = WriteState::QUEUED;
}

// A Danger action with several steps stops at the first one that's refused or gets no reply. The check register is
// then read back, so the log and Control status show where it was left.
void DeltaBdi::abort_danger_(const char *reason) {
  const DangerAction *action = this->write_action_;
  ESP_LOGE(TAG, "Danger action '%s' stopped at step %u of %u: %s; reading register %u back", action->label,
           this->write_step_ + 1, action->step_count, reason, action->check_addr);
  this->publish_status_("Stopped: %s at step %u of %u (%s); check it", action->label, this->write_step_ + 1,
                        action->step_count, reason);
  this->write_action_ = nullptr;
  this->write_state_ = WriteState::READBACK;
}

#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
// Setting a trip time doesn't write it: it arms the usual Danger challenge for that value, checked again at
// confirmation.
void DeltaBdi::trip_time_select(uint16_t addr, float seconds) {
  this->challenge_.clear();
  int i = find_trip_time(addr);
  if (i < 0)
    return;
  const TripTimeLimit &limit = TRIP_TIME_LIMITS[i];
  uint16_t raw = 0;
  Refusal refusal = Refusal::NONE;
  if (this->utility_code_ != TRIP_TIME_UTILITY_CODE) {
    refusal = Refusal::WRONG_UTILITY_CODE;
  } else if (!encode_trip_time(limit, seconds, &raw)) {
    refusal = Refusal::OUT_OF_RANGE;
  } else {
    refusal = check_danger(this->danger_gate_());
  }
  if (refusal == Refusal::NONE && !make_trip_time_action(limit, raw, &this->trip_action_))
    refusal = Refusal::OUT_OF_RANGE;
  char prompt[DANGER_PROMPT_LEN + 8];
  if (refusal != Refusal::NONE) {
    ESP_LOGW(TAG, "%s time %.2f s refused: %s (allowed %u.%02u to %u.%02u s)", limit.name, seconds,
             refusal_reason(refusal), limit.min_raw / 100u, limit.min_raw % 100u, limit.max_raw / 100u,
             limit.max_raw % 100u);
    this->publish_status_("Refused: %s time %.2f s: %s", limit.name, seconds, refusal_reason(refusal));
    std::snprintf(prompt, sizeof(prompt), "Refused: %s", refusal_reason(refusal));
    this->end_danger_(prompt);
    uint32_t current = 0;
    if (this->watched_value_(addr, &current))
      this->publish_trip_time_(i, current);
    return;
  }
  this->challenge_.issue(&this->trip_action_.action, uint16_t(1000 + random_uint32() % 9000), millis());
  char want[DANGER_PROMPT_LEN];
  this->challenge_.expected(want, sizeof(want));
  std::snprintf(prompt, sizeof(prompt), "Type: %s", want);
  this->publish_danger_prompt_(prompt);
  ESP_LOGW(TAG, "Danger action '%s' armed: type the code shown within 60 s", this->trip_action_.label);
}

void DeltaBdi::publish_trip_time_(int index, uint32_t raw) {
#ifdef USE_NUMBER
  if (index >= 0 && this->trip_time_numbers_[index] != nullptr)
    this->trip_time_numbers_[index]->publish_state(float(raw & 0xFFFF) / 100.0f);
#endif
}

#ifdef USE_NUMBER
void DeltaBdi::set_trip_time_number(uint16_t addr, DeltaBdiTripTimeNumber *number) {
  int i = find_trip_time(addr);
  if (i >= 0)
    this->trip_time_numbers_[i] = number;
}
#endif
#endif

void DeltaBdi::watch_value_(uint16_t addr, uint32_t value) {
  for (size_t i = 0; i < this->watched_count_; i++) {
    if (this->watched_[i].addr == addr) {
      this->watched_[i].value = value;
      return;
    }
  }
  bool wanted = false;
  for (size_t i = 0; i < DANGER_ACTIONS_COUNT; i++)
    wanted = wanted || DANGER_ACTIONS[i].check_addr == addr;
#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
  wanted = wanted || find_trip_time(addr) >= 0;
#endif
  if (wanted && this->watched_count_ < sizeof(this->watched_) / sizeof(this->watched_[0]))
    this->watched_[this->watched_count_++] = {addr, value};
}

bool DeltaBdi::watched_value_(uint16_t addr, uint32_t *value) const {
  for (size_t i = 0; i < this->watched_count_; i++) {
    if (this->watched_[i].addr == addr) {
      *value = this->watched_[i].value;
      return true;
    }
  }
  return false;
}
#endif

}  // namespace esphome::delta_bdi

#endif  // USE_ESP32 && USE_DELTA_BDI_CLIENT
