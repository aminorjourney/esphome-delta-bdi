#include "controls.h"

#if defined(USE_ESP32) && defined(USE_DELTA_BDI_CLIENT) && defined(USE_DELTA_BDI_WRITES)

#include <cmath>

#include "delta_bdi.h"
#include "esphome/core/log.h"

namespace esphome::delta_bdi {

ESPHOME_LOG_TAG(TAG, "delta_bdi");

#ifdef USE_DELTA_BDI_CAUTION
#ifdef USE_NUMBER
void DeltaBdiNumber::control(float value) { this->parent_->request_write(this->addr_, std::lround(value)); }
#endif

#ifdef USE_SELECT
void DeltaBdiModeSelect::control(size_t index) {
  uint8_t code = 0;
  if (!operating_mode_code(this->option_at(index), &code)) {
    ESP_LOGW(TAG, "Write refused: operating mode '%s' cannot be written", this->option_at(index));
    this->parent_->republish_control(REG_OPERATING_MODE);
    return;
  }
  this->parent_->request_write(REG_OPERATING_MODE, code);
}
#endif

#ifdef USE_DATETIME_TIME
void DeltaBdiTime::publish_time(uint8_t hour, uint8_t minute) {
  this->hour_ = hour;
  this->minute_ = minute;
  this->second_ = 0;
  this->publish_state();
}

void DeltaBdiTime::control(const datetime::TimeCall &call) {
  uint8_t hour = call.get_hour().value_or(this->hour_);
  uint8_t minute = call.get_minute().value_or(this->minute_);
  this->parent_->request_write(this->addr_, encode_time(hour, minute));
}
#endif

#ifdef USE_SWITCH
void DeltaBdiAcknowledgeSwitch::write_state(bool state) { this->parent_->set_acknowledge(state); }

void DeltaBdiSleepSwitch::write_state(bool state) { this->parent_->request_sleep(state); }

void DeltaBdiSolarOnlySwitch::write_state(bool state) { this->parent_->request_write(REG_SOLAR_ONLY, state ? 1 : 0); }
#endif

#ifdef USE_BUTTON
void DeltaBdiDarkStartShutdownButton::press_action() { this->parent_->request_write(REG_DS_SHUTDOWN, 1); }
#endif
#endif  // USE_DELTA_BDI_CAUTION

#ifdef USE_DELTA_BDI_DANGER
#ifdef USE_SELECT
void DeltaBdiDangerSelect::control(size_t index) { this->parent_->danger_select(this->option_at(index)); }
#endif

#ifdef USE_TEXT
void DeltaBdiDangerText::control(const std::string &value) { this->parent_->danger_confirm(value); }
#endif

#if defined(USE_DELTA_BDI_DANGER_TRIP_TIMES) && defined(USE_NUMBER)
void DeltaBdiTripTimeNumber::control(float value) { this->parent_->trip_time_select(this->addr_, value); }
#endif
#endif  // USE_DELTA_BDI_DANGER

}  // namespace esphome::delta_bdi

#endif
