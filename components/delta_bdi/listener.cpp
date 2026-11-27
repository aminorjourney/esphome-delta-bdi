#include "listener.h"

#include <cstdio>

#include "esphome/core/log.h"

namespace esphome::delta_bdi {

ESPHOME_LOG_TAG(TAG, "delta_bdi");

bool DeltaBdiListener::parse_device(const ble_device_base::ESPBTDevice &device) {
  char model[MODEL_LEN];
  if (!model_from_name(device.get_name().c_str(), model, sizeof(model)))
    return false;
  if (this->is_own_advert(device, model))
    return false;
  uint64_t addr = device.address_uint64();
  for (size_t i = 0; i < this->discovered_count_; i++) {
    if (this->discovered_[i] == addr)
      return false;
  }
  if (this->discovered_count_ < MAX_DISCOVERED)
    this->discovered_[this->discovered_count_++] = addr;
  char mac[ble_device_base::ESPBTDevice::MAC_ADDRESS_PRETTY_BUFFER_SIZE];
  device.address_str_to(mac);
  ESP_LOGI(TAG, "Found Delta BDI %s (MAC: %s, RSSI %d dBm), use this MAC as your ble_client mac_address", model, mac,
           device.get_rssi());
  ESP_LOGD(TAG, "Advertised name: %s", device.get_name().c_str());
#ifdef USE_TEXT_SENSOR
  if (this->discovered_text_sensor_ != nullptr) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%s %s", model, mac);
    this->discovered_text_sensor_->publish_state(buf);
  }
#endif
  return false;
}

}  // namespace esphome::delta_bdi
