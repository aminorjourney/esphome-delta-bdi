import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC
from esphome.types import ConfigType

from . import CONF_DELTA_BDI_ID, DELTA_BDI_COMPONENT_SCHEMA, final_validate_platform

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
    "discovered": text_sensor.text_sensor_schema(
        icon="mdi:bluetooth-audio",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
}

CONFIG_SCHEMA = DELTA_BDI_COMPONENT_SCHEMA.extend(
    {cv.Optional(key): schema for key, schema in TEXT_SENSORS.items()}
)


FINAL_VALIDATE_SCHEMA = final_validate_platform(("discovered",))


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_DELTA_BDI_ID])
    for key in TEXT_SENSORS:
        if conf := config.get(key):
            sens = await text_sensor.new_text_sensor(conf)
            cg.add(getattr(hub, f"set_{key}_text_sensor")(sens))
