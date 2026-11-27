import esphome.codegen as cg
from esphome.components import datetime
import esphome.config_validation as cv
from esphome.const import (
    CONF_DISABLED_BY_DEFAULT,
    CONF_ENTITY_CATEGORY,
    ENTITY_CATEGORY_CONFIG,
)
from esphome.types import ConfigType

from . import (
    CONF_DELTA_BDI_ID,
    DELTA_BDI_COMPONENT_SCHEMA,
    delta_bdi_ns,
    final_validate_controls,
)

DEPENDENCIES = ["delta_bdi"]

DeltaBdiTime = delta_bdi_ns.class_("DeltaBdiTime", datetime.TimeEntity)

TIMES = {
    "self_consumption_start": 46550,
    "self_consumption_end": 46551,
}

_TIME_SCHEMA = datetime.time_schema(DeltaBdiTime).extend(
    {
        cv.Optional(CONF_DISABLED_BY_DEFAULT, default=True): cv.boolean,
        cv.Optional(
            CONF_ENTITY_CATEGORY, default=ENTITY_CATEGORY_CONFIG
        ): cv.entity_category,
    }
)

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {cv.Optional(key): _TIME_SCHEMA for key in TIMES}
)

FINAL_VALIDATE_SCHEMA = final_validate_controls


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    for key, register in TIMES.items():
        if conf := config.get(key):
            entity = await datetime.new_datetime(conf)
            cg.add(entity.set_register(register))
            cg.add(entity.set_parent(hub))
            cg.add(hub.add_control_time(entity))
