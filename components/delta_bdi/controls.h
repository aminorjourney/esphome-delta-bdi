#pragma once

#include "esphome/core/defines.h"

#if defined(USE_ESP32) && defined(USE_DELTA_BDI_CLIENT) && defined(USE_DELTA_BDI_CAUTION)

#include "esphome/core/helpers.h"

#ifdef USE_NUMBER
#include "esphome/components/number/number.h"
#endif
#ifdef USE_SELECT
#include "esphome/components/select/select.h"
#endif
#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif
#ifdef USE_DATETIME_TIME
#include "esphome/components/datetime/time_entity.h"
#endif

namespace esphome::delta_bdi {

class DeltaBdi;

#ifdef USE_NUMBER
class DeltaBdiNumber : public number::Number, public Parented<DeltaBdi> {
 public:
  void set_register(uint16_t addr) { this->addr_ = addr; }
  uint16_t get_register() const { return this->addr_; }

 protected:
  void control(float value) override;
  uint16_t addr_{0};
};
#endif

#ifdef USE_SELECT
class DeltaBdiModeSelect : public select::Select, public Parented<DeltaBdi> {
 protected:
  void control(size_t index) override;
};
#endif

#ifdef USE_DATETIME_TIME
class DeltaBdiTime : public datetime::TimeEntity, public Parented<DeltaBdi> {
 public:
  void set_register(uint16_t addr) { this->addr_ = addr; }
  uint16_t get_register() const { return this->addr_; }
  void publish_time(uint8_t hour, uint8_t minute);

 protected:
  void control(const datetime::TimeCall &call) override;
  uint16_t addr_{0};
};
#endif

#ifdef USE_SWITCH
class DeltaBdiAcknowledgeSwitch : public switch_::Switch, public Parented<DeltaBdi> {
 protected:
  void write_state(bool state) override;
};
#endif

}  // namespace esphome::delta_bdi

#endif
