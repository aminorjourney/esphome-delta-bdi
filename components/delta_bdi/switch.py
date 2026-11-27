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
DeltaBdiSleepSwitch = delta_bdi_ns.class_("DeltaBdiSleepSwitch", switch.Switch)
DeltaBdiSolarOnlySwitch = delta_bdi_ns.class_("DeltaBdiSolarOnlySwitch", switch.Switch)

CONF_ACKNOWLEDGE_RISK = "acknowledge_risk"
CONF_SLEEP_MODE = "sleep_mode"
CONF_SOLAR_ONLY = "solar_only"


def _control(class_, icon: str) -> cv.Schema:
    return switch.switch_schema(
        class_,
        block_inverted=True,
        default_restore_mode="DISABLED",
        entity_category=ENTITY_CATEGORY_CONFIG,
        icon=icon,
    ).extend({cv.Optional(CONF_DISABLED_BY_DEFAULT, default=True): cv.boolean})


CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {
        cv.Optional(CONF_ACKNOWLEDGE_RISK): switch.switch_schema(
            DeltaBdiAcknowledgeSwitch,
            block_inverted=True,
            default_restore_mode="ALWAYS_OFF",
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:alert",
        ).extend({cv.Optional(CONF_DISABLED_BY_DEFAULT, default=True): cv.boolean}),
        cv.Optional(CONF_SLEEP_MODE): _control(DeltaBdiSleepSwitch, "mdi:sleep"),
        cv.Optional(CONF_SOLAR_ONLY): _control(
            DeltaBdiSolarOnlySwitch, "mdi:solar-power"
        ),
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_controls


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    if conf := config.get(CONF_ACKNOWLEDGE_RISK):
        sw = await switch.new_switch(conf)
        cg.add(sw.set_parent(hub))
        cg.add(hub.set_acknowledge_risk_switch(sw))
    if conf := config.get(CONF_SLEEP_MODE):
        sw = await switch.new_switch(conf)
        cg.add(sw.set_parent(hub))
        cg.add(hub.set_sleep_mode_switch(sw))
    if conf := config.get(CONF_SOLAR_ONLY):
        sw = await switch.new_switch(conf)
        cg.add(sw.set_parent(hub))
        cg.add(hub.set_solar_only_switch(sw))
