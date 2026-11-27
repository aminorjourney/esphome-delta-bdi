import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import (
    CONF_DISABLED_BY_DEFAULT,
    CONF_MODE,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_POWER,
    ENTITY_CATEGORY_CONFIG,
    UNIT_PERCENT,
    UNIT_WATT,
)
from esphome.types import ConfigType

from . import (
    CONF_DELTA_BDI_ID,
    DELTA_BDI_COMPONENT_SCHEMA,
    delta_bdi_ns,
    final_validate_controls,
)

DEPENDENCIES = ["delta_bdi"]

DeltaBdiNumber = delta_bdi_ns.class_("DeltaBdiNumber", number.Number)


def _schema(unit: str, device_class: str, icon: str) -> cv.Schema:
    return number.number_schema(
        DeltaBdiNumber,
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

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {cv.Optional(key): _schema(*spec[4:]) for key, spec in NUMBERS.items()}
)

FINAL_VALIDATE_SCHEMA = final_validate_controls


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
