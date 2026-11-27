import esphome.codegen as cg
from esphome.components import ble_client
import esphome.config_validation as cv
from esphome.const import CONF_ID
from esphome.types import ConfigType

CODEOWNERS = ["@aminorjourney"]
DEPENDENCIES = ["ble_client"]
MULTI_CONF = True

CONF_DELTA_BDI_ID = "delta_bdi_id"

delta_bdi_ns = cg.esphome_ns.namespace("delta_bdi")
DeltaBdi = delta_bdi_ns.class_(
    "DeltaBdi", ble_client.BLEClientNode, cg.PollingComponent
)

DELTA_BDI_COMPONENT_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DELTA_BDI_ID): cv.use_id(DeltaBdi),
    }
)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(DeltaBdi),
        }
    )
    .extend(ble_client.BLE_CLIENT_SCHEMA)
    .extend(cv.polling_component_schema("500ms"))
)


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await ble_client.register_ble_node(var, config)
