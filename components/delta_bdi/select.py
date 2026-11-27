import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import CONF_DISABLED_BY_DEFAULT, ENTITY_CATEGORY_CONFIG
from esphome.types import ConfigType

from . import (
    CONF_DELTA_BDI_ID,
    DELTA_BDI_COMPONENT_SCHEMA,
    delta_bdi_ns,
    final_validate_controls,
)

DEPENDENCIES = ["delta_bdi"]

DeltaBdiModeSelect = delta_bdi_ns.class_("DeltaBdiModeSelect", select.Select)

CONF_OPERATING_MODE = "operating_mode"

# Must match OPERATING_MODES in protocol.cpp. "Other" shows a mode the inverter reports that can't be written here.
OPERATING_MODES = [
    "Self-Consumption",
    "Charge Excess Solar",
    "Solar Only Backup",
    "Discharge TOU",
    "Discharge Limit",
    "Charge Excess Solar + Discharge TOU",
    "Charge Excess Solar + Discharge Limit",
    "Solar Only Backup + Discharge Limit",
    "Other",
]

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {
        cv.Optional(CONF_OPERATING_MODE): select.select_schema(
            DeltaBdiModeSelect,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:state-machine",
        ).extend({cv.Optional(CONF_DISABLED_BY_DEFAULT, default=True): cv.boolean}),
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_controls


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    if conf := config.get(CONF_OPERATING_MODE):
        sel = await select.new_select(conf, options=OPERATING_MODES)
        cg.add(sel.set_parent(hub))
        cg.add(hub.set_operating_mode_select(sel))
