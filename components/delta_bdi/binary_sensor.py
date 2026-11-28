import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_PROBLEM,
    ENTITY_CATEGORY_DIAGNOSTIC,
)
from esphome.types import ConfigType

from . import CONF_DELTA_BDI_ID, DELTA_BDI_COMPONENT_SCHEMA, final_validate_platform

DEPENDENCIES = ["delta_bdi"]

BINARY_SENSORS = {
    "link_connected": binary_sensor.binary_sensor_schema(
        device_class=DEVICE_CLASS_CONNECTIVITY,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "fault": binary_sensor.binary_sensor_schema(
        device_class=DEVICE_CLASS_PROBLEM,
    ),
    "grid_present": binary_sensor.binary_sensor_schema(
        device_class=DEVICE_CLASS_POWER,
    ),
    "grid_relay_closed": binary_sensor.binary_sensor_schema(
        icon="mdi:electric-switch-closed",
    ),
    "grid_meter_online": binary_sensor.binary_sensor_schema(
        device_class=DEVICE_CLASS_CONNECTIVITY,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "solar_meter_online": binary_sensor.binary_sensor_schema(
        device_class=DEVICE_CLASS_CONNECTIVITY,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "cloud_connected": binary_sensor.binary_sensor_schema(
        device_class=DEVICE_CLASS_CONNECTIVITY,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "battery_installed": binary_sensor.binary_sensor_schema(
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        icon="mdi:home-battery-outline",
    ),
}

# Grid-code function switches (register 49909), read only.
GRID_CODE_BINARY_SENSORS = {
    key: binary_sensor.binary_sensor_schema(
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        icon="mdi:transmission-tower-export",
    )
    for key in (
        "fixed_power_enabled",
        "fixed_power_factor_enabled",
        "volt_var_enabled",
        "freq_watt_enabled",
        "volt_watt_enabled",
    )
}

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {
        cv.Optional(key): schema
        for key, schema in (BINARY_SENSORS | GRID_CODE_BINARY_SENSORS).items()
    }
)


FINAL_VALIDATE_SCHEMA = final_validate_platform(())


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    for key in BINARY_SENSORS | GRID_CODE_BINARY_SENSORS:
        if conf := config.get(key):
            if key in GRID_CODE_BINARY_SENSORS:
                cg.add_define("USE_DELTA_BDI_GRID_CODE")
            sens = await binary_sensor.new_binary_sensor(conf)
            cg.add(getattr(hub, f"set_{key}_binary_sensor")(sens))
