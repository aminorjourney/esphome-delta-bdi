import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from . import (
    CONF_CAUTION_CONTROLS,
    CONF_DANGER_CONTROLS,
    CONF_DELTA_BDI_ID,
    DELTA_BDI_COMPONENT_SCHEMA,
    _hub_config_for,
    final_validate_platform,
    final_validate_tiers,
)

DEPENDENCIES = ["delta_bdi"]

_FAULT = text_sensor.text_sensor_schema(icon="mdi:alert-circle-outline")
_CODE = text_sensor.text_sensor_schema(
    icon="mdi:numeric",
    entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
)

_IDENTITY = text_sensor.text_sensor_schema(
    icon="mdi:information-outline",
    entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
)

TEXT_SENSORS = {
    "running_mode": text_sensor.text_sensor_schema(icon="mdi:state-machine"),
    "grid_status": text_sensor.text_sensor_schema(icon="mdi:transmission-tower"),
    "grid_profile": text_sensor.text_sensor_schema(
        icon="mdi:certificate",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "battery_state": text_sensor.text_sensor_schema(
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "power_stage_faults": _FAULT,
    "grid_safety_faults": _FAULT,
    "energy_management_faults": _FAULT,
    "system_faults": _FAULT,
    "truck_dc_converter_faults": _FAULT,
    "backup_transfer_faults": _FAULT,
    "battery_faults": _FAULT,
    "power_stage_fault_code": _CODE,
    "grid_safety_fault_code": _CODE,
    "energy_management_fault_code": _CODE,
    "system_fault_code": _CODE,
    "truck_dc_converter_fault_code": _CODE,
    "backup_transfer_fault_code": _CODE,
    "battery_fault_code": _CODE,
    "unidentified_40390": _CODE,
    "unidentified_40392": _CODE,
    "unidentified_40396": _CODE,
    "model": _IDENTITY,
    "serial_number": _IDENTITY,
    "system_version": _IDENTITY,
    "power_version": _IDENTITY,
    "safety_version": _IDENTITY,
    "d2d_version": _IDENTITY,
    "whb_version": _IDENTITY,
    "installation_type": _IDENTITY,
    "fingerprint": text_sensor.text_sensor_schema(
        icon="mdi:fingerprint",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "control_status": text_sensor.text_sensor_schema(
        icon="mdi:message-alert-outline",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "danger_prompt": text_sensor.text_sensor_schema(
        icon="mdi:alert-octagon",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    "discovered": text_sensor.text_sensor_schema(
        icon="mdi:bluetooth-audio",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
}

# Grid-code power priority (register 49900), read only.
GRID_CODE_TEXT_SENSORS = {
    "power_priority": text_sensor.text_sensor_schema(
        icon="mdi:transmission-tower-export",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
}

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {
        cv.Optional(key): schema
        for key, schema in (TEXT_SENSORS | GRID_CODE_TEXT_SENSORS).items()
    }
)


_check_platform = final_validate_platform(("discovered",))
_check_tiers = final_validate_tiers({"danger_prompt": CONF_DANGER_CONTROLS})


def _check_control_status(config: ConfigType) -> ConfigType:
    if "control_status" in config:
        hub = _hub_config_for(config)
        if not hub.get(CONF_CAUTION_CONTROLS) and CONF_DANGER_CONTROLS not in hub:
            raise cv.Invalid(
                f"control_status needs {CONF_CAUTION_CONTROLS} or {CONF_DANGER_CONTROLS}"
                " on the delta_bdi hub"
            )
    return config


def FINAL_VALIDATE_SCHEMA(config: ConfigType) -> ConfigType:
    return _check_control_status(_check_tiers(_check_platform(config)))


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    for key in TEXT_SENSORS | GRID_CODE_TEXT_SENSORS:
        if conf := config.get(key):
            if key in GRID_CODE_TEXT_SENSORS:
                cg.add_define("USE_DELTA_BDI_GRID_CODE")
            sens = await text_sensor.new_text_sensor(conf)
            cg.add(getattr(hub, f"set_{key}_text_sensor")(sens))
