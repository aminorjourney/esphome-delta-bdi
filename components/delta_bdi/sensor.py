import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_TIMESTAMP,
    DEVICE_CLASS_VOLTAGE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_AMPERE,
    UNIT_HERTZ,
    UNIT_PERCENT,
    UNIT_SECOND,
    UNIT_VOLT,
    UNIT_WATT,
)
from esphome.types import ConfigType

from . import (
    CONF_CAUTION_CONTROLS,
    CONF_DANGER_CONTROLS,
    CONF_DELTA_BDI_ID,
    DELTA_BDI_COMPONENT_SCHEMA,
    final_validate_platform,
    final_validate_tiers,
)

DEPENDENCIES = ["delta_bdi"]


def _power(icon: str) -> cv.Schema:
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_WATT,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_POWER,
        state_class=STATE_CLASS_MEASUREMENT,
        icon=icon,
    )


def _code() -> cv.Schema:
    return sensor.sensor_schema(
        accuracy_decimals=0,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    )


SENSORS = {
    "grid_power": _power("mdi:transmission-tower"),
    "load_power": _power("mdi:home-lightning-bolt"),
    "solar_power": _power("mdi:solar-power"),
    "grid_frequency": sensor.sensor_schema(
        unit_of_measurement=UNIT_HERTZ,
        accuracy_decimals=2,
        device_class=DEVICE_CLASS_FREQUENCY,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    "truck_dc_power": _power("mdi:car-electric"),
    "truck_dc_voltage": sensor.sensor_schema(
        unit_of_measurement=UNIT_VOLT,
        accuracy_decimals=1,
        device_class=DEVICE_CLASS_VOLTAGE,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    "truck_dc_current": sensor.sensor_schema(
        unit_of_measurement=UNIT_AMPERE,
        accuracy_decimals=1,
        device_class=DEVICE_CLASS_CURRENT,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    "battery_charge_power": _power("mdi:battery-arrow-up"),
    "battery_discharge_power": _power("mdi:battery-arrow-down"),
    "battery_level": sensor.sensor_schema(
        unit_of_measurement=UNIT_PERCENT,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_BATTERY,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    "battery_health": sensor.sensor_schema(
        unit_of_measurement=UNIT_PERCENT,
        accuracy_decimals=0,
        state_class=STATE_CLASS_MEASUREMENT,
        icon="mdi:battery-heart-variant",
    ),
    "battery_status_code": sensor.sensor_schema(
        accuracy_decimals=0,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "dark_start_battery_voltage": sensor.sensor_schema(
        unit_of_measurement=UNIT_VOLT,
        accuracy_decimals=2,
        device_class=DEVICE_CLASS_VOLTAGE,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        icon="mdi:car-battery",
    ),
    "inverter_state_code": _code(),
    "op_state_code": _code(),
    "grid_presence_code": _code(),
    "busbar_rating": sensor.sensor_schema(
        unit_of_measurement=UNIT_AMPERE,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_CURRENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        icon="mdi:fuse",
    ),
    "dark_start_shutdown": sensor.sensor_schema(
        device_class=DEVICE_CLASS_TIMESTAMP,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        icon="mdi:battery-off-outline",
    ),
    "data_age": sensor.sensor_schema(
        unit_of_measurement=UNIT_SECOND,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_DURATION,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        icon="mdi:timer-sand",
    ),
    "gate_time_left": sensor.sensor_schema(
        unit_of_measurement=UNIT_SECOND,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_DURATION,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        icon="mdi:timer-lock-open-outline",
    ),
}

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {cv.Optional(key): schema for key, schema in SENSORS.items()}
)


_check_platform = final_validate_platform(())
_check_tiers = final_validate_tiers(
    {
        "dark_start_shutdown": CONF_CAUTION_CONTROLS,
        "gate_time_left": (CONF_CAUTION_CONTROLS, CONF_DANGER_CONTROLS),
    }
)


def FINAL_VALIDATE_SCHEMA(config: ConfigType) -> ConfigType:
    return _check_tiers(_check_platform(config))


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    for key in SENSORS:
        if conf := config.get(key):
            sens = await sensor.new_sensor(conf)
            cg.add(getattr(hub, f"set_{key}_sensor")(sens))
