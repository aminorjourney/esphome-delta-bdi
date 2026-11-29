import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_POWER_FACTOR,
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
        icon="mdi:current-dc",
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


def _setting(
    unit: str | None, decimals: int, device_class: str | None = None
) -> cv.Schema:
    extra = (
        {"device_class": device_class}
        if device_class
        else {"icon": "mdi:transmission-tower-export"}
    )
    if unit:
        extra["unit_of_measurement"] = unit
    return sensor.sensor_schema(
        accuracy_decimals=decimals,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        **extra,
    )


def _pct(decimals: int) -> cv.Schema:
    return _setting(UNIT_PERCENT, decimals)


def _secs() -> cv.Schema:
    return _setting(UNIT_SECOND, 2, DEVICE_CLASS_DURATION)


def _secs_tenths() -> cv.Schema:
    return _setting(UNIT_SECOND, 1, DEVICE_CLASS_DURATION)


def _hz() -> cv.Schema:
    return _setting(UNIT_HERTZ, 2, DEVICE_CLASS_FREQUENCY)


# Grid-code settings (utility codes below 10), read only: key -> register.
GRID_CODE_SENSORS = {
    "sync_time": (50033, _secs()),
    "sync_voltage_low": (50034, _pct(1)),
    "sync_voltage_high": (50035, _pct(1)),
    "sync_frequency_low": (50036, _hz()),
    "sync_frequency_high": (50037, _hz()),
    "soft_start_ramp": (49906, _setting("%/min", 1)),
    "normal_ramp": (49901, _setting("%/min", 1)),
    "ov2_voltage": (41616, _pct(0)),
    "ov2_time": (41613, _secs()),
    "ov1_voltage": (41618, _pct(0)),
    "ov1_time": (41617, _secs()),
    "uv1_voltage": (41226, _pct(0)),
    "uv1_time": (41225, _secs()),
    "uv2_voltage": (41222, _pct(0)),
    "uv2_time": (41221, _secs()),
    "uv3_voltage": (41218, _pct(0)),
    "uv3_time": (41217, _secs()),
    "of2_frequency": (44014, _hz()),
    "of2_time": (44013, _secs()),
    "of1_frequency": (44018, _hz()),
    "of1_time": (44017, _secs()),
    "uf1_frequency": (43618, _hz()),
    "uf1_time": (43617, _secs()),
    "uf2_frequency": (43614, _hz()),
    "uf2_time": (43613, _secs()),
    "fixed_power_limit": (40611, _pct(1)),
    "freq_watt_start": (41091, _hz()),
    "freq_watt_stop": (41092, _hz()),
    "freq_watt_gradient": (41090, _setting("%/Hz", 1)),
    "freq_watt_response_time": (49913, _secs_tenths()),
    "volt_watt_v1": (42416, _pct(1)),
    "volt_watt_p1": (42417, _pct(1)),
    "volt_watt_v2": (42418, _pct(1)),
    "volt_watt_p2": (42419, _pct(1)),
    "volt_watt_response_time": (49912, _secs_tenths()),
    "fixed_power_factor": (40616, _setting(None, 3, DEVICE_CLASS_POWER_FACTOR)),
    "volt_var_v1": (40714, _pct(1)),
    "volt_var_q1": (40715, _pct(1)),
    "volt_var_v2": (40716, _pct(1)),
    "volt_var_q2": (40717, _pct(1)),
    "volt_var_v3": (40718, _pct(1)),
    "volt_var_q3": (40719, _pct(1)),
    "volt_var_v4": (40720, _pct(1)),
    "volt_var_q4": (40721, _pct(1)),
    "volt_var_response_time": (40762, _secs_tenths()),
}

GRID_CODE_OTHER_SENSORS = {
    "grid_nominal_voltage": sensor.sensor_schema(
        unit_of_measurement=UNIT_VOLT,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_VOLTAGE,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
}

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {cv.Optional(key): schema for key, schema in SENSORS.items()}
    | {cv.Optional(key): schema for key, (_, schema) in GRID_CODE_SENSORS.items()}
    | {cv.Optional(key): schema for key, schema in GRID_CODE_OTHER_SENSORS.items()}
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
    for key, (addr, _) in GRID_CODE_SENSORS.items():
        if conf := config.get(key):
            cg.add_define("USE_DELTA_BDI_GRID_CODE")
            sens = await sensor.new_sensor(conf)
            cg.add(hub.set_grid_code_sensor(addr, sens))
    for key in GRID_CODE_OTHER_SENSORS:
        if conf := config.get(key):
            cg.add_define("USE_DELTA_BDI_GRID_CODE")
            sens = await sensor.new_sensor(conf)
            cg.add(getattr(hub, f"set_{key}_sensor")(sens))
