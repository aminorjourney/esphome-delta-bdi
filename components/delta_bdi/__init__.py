import esphome.codegen as cg
from esphome.components import ble_client, ble_device_base
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_PLATFORM
import esphome.final_validate as fv
from esphome.types import ConfigType

AUTO_LOAD = ["ble_device_base"]
CODEOWNERS = ["@aminorjourney"]
DEPENDENCIES = ["esp32_ble_tracker"]
MULTI_CONF = True

CONF_DELTA_BDI_ID = "delta_bdi_id"
CONF_BLE_CLIENT_ID = ble_client.CONF_BLE_CLIENT_ID
CONF_CAUTION_CONTROLS = "caution_controls"

delta_bdi_ns = cg.esphome_ns.namespace("delta_bdi")
DeltaBdiListener = delta_bdi_ns.class_(
    "DeltaBdiListener", ble_device_base.ESPBTDeviceListener
)
DeltaBdi = delta_bdi_ns.class_(
    "DeltaBdi", ble_client.BLEClientNode, DeltaBdiListener, cg.PollingComponent
)

DELTA_BDI_COMPONENT_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DELTA_BDI_ID): cv.use_id(DeltaBdiListener),
    }
)


def _select_type(config: ConfigType) -> ConfigType:
    if CONF_BLE_CLIENT_ID in config:
        config[CONF_ID].type = DeltaBdi
    elif config[CONF_CAUTION_CONTROLS]:
        raise cv.Invalid(f"{CONF_CAUTION_CONTROLS} needs {CONF_BLE_CLIENT_ID}")
    return config


CONFIG_SCHEMA = cv.All(
    ble_device_base.rename_legacy_hub_id("delta_bdi"),
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(DeltaBdiListener),
            cv.Optional(CONF_BLE_CLIENT_ID): cv.use_id(ble_client.BLEClient),
            cv.Optional(CONF_CAUTION_CONTROLS, default=False): cv.boolean,
        }
    )
    .extend(ble_device_base.BLE_DEVICE_SCHEMA)
    .extend(cv.polling_component_schema("500ms")),
    _select_type,
)


def final_validate_platform(allowed: tuple[str, ...] = ()):
    def validate(config: ConfigType) -> ConfigType:
        full = fv.full_config.get()
        hub_path = full.get_path_for_id(config[CONF_DELTA_BDI_ID])[:-1]
        if CONF_BLE_CLIENT_ID in full.get_config_for_path(hub_path):
            return config
        extra = [
            key
            for key in config
            if key not in allowed and key not in (CONF_DELTA_BDI_ID, CONF_PLATFORM)
        ]
        if extra:
            raise cv.Invalid(
                f"{', '.join(extra)} {'needs' if len(extra) == 1 else 'need'} "
                "ble_client_id on the delta_bdi hub; "
                "without it, delta_bdi only discovers inverters"
            )
        return config

    return validate


def final_validate_controls(config: ConfigType) -> ConfigType:
    full = fv.full_config.get()
    hub_path = full.get_path_for_id(config[CONF_DELTA_BDI_ID])[:-1]
    if not full.get_config_for_path(hub_path).get(CONF_CAUTION_CONTROLS):
        raise cv.Invalid(
            f"delta_bdi controls need {CONF_CAUTION_CONTROLS}: true on the delta_bdi hub"
        )
    return config


async def to_code(config: ConfigType) -> None:
    if CONF_BLE_CLIENT_ID in config:
        cg.add_define("USE_DELTA_BDI_CLIENT")
        if config[CONF_CAUTION_CONTROLS]:
            cg.add_define("USE_DELTA_BDI_CAUTION")
        var = cg.new_Pvariable(config[CONF_ID])
        await cg.register_component(var, config)
        await ble_client.register_ble_node(var, config)
    else:
        var = cg.new_Pvariable(config[CONF_ID])
    await ble_device_base.register_ble_device(var, config)
