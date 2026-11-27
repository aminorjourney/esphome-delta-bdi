import esphome.codegen as cg
from esphome.components import text
import esphome.config_validation as cv
from esphome.const import CONF_DISABLED_BY_DEFAULT, ENTITY_CATEGORY_CONFIG
from esphome.types import ConfigType

from . import (
    CONF_DANGER_CONTROLS,
    CONF_DELTA_BDI_ID,
    DELTA_BDI_COMPONENT_SCHEMA,
    delta_bdi_ns,
    final_validate_tiers,
)

DEPENDENCIES = ["delta_bdi"]

DeltaBdiDangerText = delta_bdi_ns.class_("DeltaBdiDangerText", text.Text)

CONF_DANGER_CONFIRM = "danger_confirm"

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {
        cv.Optional(CONF_DANGER_CONFIRM): text.text_schema(
            DeltaBdiDangerText,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:form-textbox-password",
            mode="TEXT",
        ).extend({cv.Optional(CONF_DISABLED_BY_DEFAULT, default=True): cv.boolean}),
    }
)

FINAL_VALIDATE_SCHEMA = final_validate_tiers(
    {CONF_DANGER_CONFIRM: CONF_DANGER_CONTROLS}
)


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    if conf := config.get(CONF_DANGER_CONFIRM):
        entity = await text.new_text(conf, max_length=64)
        cg.add(entity.set_parent(hub))
        cg.add(hub.set_danger_confirm_text(entity))
