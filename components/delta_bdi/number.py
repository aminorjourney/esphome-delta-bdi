import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import (
    CONF_DISABLED_BY_DEFAULT,
    CONF_MODE,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_POWER,
    ENTITY_CATEGORY_CONFIG,
    UNIT_PERCENT,
    UNIT_SECOND,
    UNIT_WATT,
)
from esphome.types import ConfigType

from . import (
    CONF_ACTIONS,
    CONF_DANGER_CONTROLS,
    CONF_DELTA_BDI_ID,
    DELTA_BDI_COMPONENT_SCHEMA,
    _hub_config_for,
    delta_bdi_ns,
    final_validate_controls,
)

DEPENDENCIES = ["delta_bdi"]

DeltaBdiNumber = delta_bdi_ns.class_("DeltaBdiNumber", number.Number)
DeltaBdiTripTimeNumber = delta_bdi_ns.class_("DeltaBdiTripTimeNumber", number.Number)


def _schema(unit: str, device_class: str, icon: str, cls=DeltaBdiNumber) -> cv.Schema:
    return number.number_schema(
        cls,
        entity_category=ENTITY_CATEGORY_CONFIG,
        unit_of_measurement=unit,
        device_class=device_class,
        icon=icon,
    ).extend(
        {
            cv.Optional(CONF_DISABLED_BY_DEFAULT, default=True): cv.boolean,
            cv.Optional(CONF_MODE, default="BOX"): cv.enum(
                number.NUMBER_MODES, upper=True
            ),
        }
    )


# Each entry: register, min, max, step, unit, device class, icon.
NUMBERS = {
    "backup_reserve": (
        46554,
        -32768,
        32767,
        1,
        UNIT_PERCENT,
        DEVICE_CLASS_BATTERY,
        "mdi:battery-lock",
    ),
    "protection_limit": (
        46606,
        -32768,
        32767,
        1,
        UNIT_PERCENT,
        DEVICE_CLASS_BATTERY,
        "mdi:battery-alert",
    ),
    "export_limit": (
        46552,
        -32768,
        32767,
        1,
        UNIT_WATT,
        DEVICE_CLASS_POWER,
        "mdi:transmission-tower-export",
    ),
    "max_charge_rate": (
        46555,
        -32768,
        32767,
        1,
        UNIT_WATT,
        DEVICE_CLASS_POWER,
        "mdi:battery-charging",
    ),
    "max_discharge_rate": (
        46556,
        -32768,
        32767,
        1,
        UNIT_WATT,
        DEVICE_CLASS_POWER,
        "mdi:battery-arrow-down",
    ),
}

# Must match TRIP_TIME_LIMITS in protocol.cpp. Each entry: register, min s, max s.
TRIP_TIMES = {
    "ov1_time": (41617, 1.0, 13.0),
    "uv1_time": (41225, 2.0, 21.0),
    "uv2_time": (41221, 1.0, 11.0),
    "of1_time": (44017, 2.0, 300.0),
    "uf1_time": (43617, 2.0, 300.0),
    "of2_time": (44013, 0.16, 10.0),
    "uf2_time": (43613, 0.16, 10.0),
}

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {cv.Optional(key): _schema(*spec[4:]) for key, spec in NUMBERS.items()}
).extend(
    {
        cv.Optional(key): _schema(
            UNIT_SECOND, DEVICE_CLASS_DURATION, "mdi:timer-cog", DeltaBdiTripTimeNumber
        )
        for key in TRIP_TIMES
    }
)


def _final_validate(config: ConfigType) -> ConfigType:
    if any(key in config for key in NUMBERS):
        final_validate_controls(config)
    trips = [key for key in TRIP_TIMES if key in config]
    if trips:
        danger = _hub_config_for(config).get(CONF_DANGER_CONTROLS)
        if danger is None or "trip_times" not in danger[CONF_ACTIONS]:
            raise cv.Invalid(
                f"{', '.join(trips)} need trip_times under {CONF_DANGER_CONTROLS}: "
                f"{CONF_ACTIONS} on the delta_bdi hub"
            )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    for key, (register, low, high, step, *_) in NUMBERS.items():
        if conf := config.get(key):
            num = await number.new_number(
                conf, min_value=low, max_value=high, step=step
            )
            cg.add(num.set_register(register))
            cg.add(num.set_parent(hub))
            cg.add(hub.add_control_number(num))
    for key, (register, low, high) in TRIP_TIMES.items():
        if conf := config.get(key):
            num = await number.new_number(
                conf, min_value=low, max_value=high, step=0.01
            )
            cg.add(num.set_register(register))
            cg.add(num.set_parent(hub))
            cg.add(hub.set_trip_time_number(register, num))
