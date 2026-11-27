#pragma once

#include "esphome/core/defines.h"
#include "esphome/components/ble_device_base/ble_device.h"

#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif

#include "protocol.h"

namespace esphome::delta_bdi {

// Listens for Delta BDI adverts. Without a ble_client it only logs each inverter it hears, so a user can find the
// MAC to configure. In the hub it also reads the model from the inverter's own advert.
class DeltaBdiListener : public ble_device_base::ESPBTDeviceListener {
#ifdef USE_TEXT_SENSOR
  SUB_TEXT_SENSOR(discovered)
#endif

 public:
  bool parse_device(const ble_device_base::ESPBTDevice &device) override;

 protected:
  virtual bool is_own_advert(const ble_device_base::ESPBTDevice &device, const char *model) { return false; }

  static constexpr size_t MAX_DISCOVERED = 4;
  uint64_t discovered_[MAX_DISCOVERED]{};
  size_t discovered_count_{0};
};

}  // namespace esphome::delta_bdi
