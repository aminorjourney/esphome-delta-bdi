import esphome.codegen as cg
from esphome.components import button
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

DeltaBdiDarkStartShutdownButton = delta_bdi_ns.class_(
    "DeltaBdiDarkStartShutdownButton", button.Button
)

CONF_DARK_START_SHUTDOWN = "dark_start_shutdown"

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {
        cv.Optional(CONF_DARK_START_SHUTDOWN): button.button_schema(
            DeltaBdiDarkStartShutdownButton,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:power",
        ).extend({cv.Optional(CONF_DISABLED_BY_DEFAULT, default=True): cv.boolean}),
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_controls


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    if conf := config.get(CONF_DARK_START_SHUTDOWN):
        btn = await button.new_button(conf)
        cg.add(btn.set_parent(hub))
