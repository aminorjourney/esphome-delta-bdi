import esphome.codegen as cg
from esphome.components import switch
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

DeltaBdiAcknowledgeSwitch = delta_bdi_ns.class_(
    "DeltaBdiAcknowledgeSwitch", switch.Switch
)

CONF_ACKNOWLEDGE_RISK = "acknowledge_risk"

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {
        cv.Optional(CONF_ACKNOWLEDGE_RISK): switch.switch_schema(
            DeltaBdiAcknowledgeSwitch,
            block_inverted=True,
            default_restore_mode="ALWAYS_OFF",
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:alert",
        ).extend({cv.Optional(CONF_DISABLED_BY_DEFAULT, default=True): cv.boolean}),
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_controls


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    if conf := config.get(CONF_ACKNOWLEDGE_RISK):
        sw = await switch.new_switch(conf)
        cg.add(sw.set_parent(hub))
        cg.add(hub.set_acknowledge_risk_switch(sw))
