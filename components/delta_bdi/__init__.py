import esphome.codegen as cg
from esphome.components import ble_client, ble_device_base, time
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_PLATFORM, CONF_TIME_ID
from esphome.core import CORE
import esphome.final_validate as fv
from esphome.types import ConfigType

AUTO_LOAD = ["ble_device_base"]
CODEOWNERS = ["@aminorjourney"]
DEPENDENCIES = ["esp32_ble_tracker"]
MULTI_CONF = True

CONF_DELTA_BDI_ID = "delta_bdi_id"
CONF_BLE_CLIENT_ID = ble_client.CONF_BLE_CLIENT_ID
CONF_CAUTION_CONTROLS = "caution_controls"
CONF_DANGER_CONTROLS = "danger_controls"
CONF_ACTIONS = "actions"
CONF_I_UNDERSTAND = "i_understand"

# The phrase must be typed exactly, so Danger can't be switched on by copying example YAML. Each DANGER_ACTIONS key
# compiles in its own actions.
DANGER_PHRASE = "This can disable my inverter or break my grid connection"
UTILITY_CODES = [
    "IEEE 1547",
    "IEEE 1547a",
    "CA Rule 21",
    "Hawaii/Oahu/Maui",
    "Molokai/Lanai",
    "Puerto Rico",
    "New England",
    "NYSEG",
    "Kauai",
    "IEEE 1547-2018",
    "IEEE 1547-2018 HECO",
    "IEEE 1547-2018 NY",
    "IEEE 1547-2018 BGE",
    "IEEE 1547-2018 PE",
    "IEEE 1547-2018 PHI",
    "IEEE 1547-2018 NY ORU",
    "IEEE 1547-2018 RPU",
    "IEEE 1547-2018 Ameren",
    "IEEE 1547-2018 Sawnee EMC",
]

DANGER_ACTIONS = {
    "zero_export": ["Enable zero export", "Disable zero export"],
    "utility_code": [f"Set utility code: {name}" for name in UTILITY_CODES],
    "disable_ems": ["Disable EMS"],
    # Set through the trip-time numbers, not the Danger action select.
    "trip_times": [],
}
DANGER_GRID_CODE_ACTIONS = ("trip_times",)


def _danger_phrase(value):
    value = cv.string(value)
    if value != DANGER_PHRASE:
        raise cv.Invalid(f'{CONF_I_UNDERSTAND} must be exactly "{DANGER_PHRASE}"')
    return value


DANGER_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_ACTIONS): cv.All(
            cv.ensure_list(cv.one_of(*DANGER_ACTIONS, lower=True)), cv.Length(min=1)
        ),
        cv.Required(CONF_I_UNDERSTAND): _danger_phrase,
    }
)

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
    elif CONF_DANGER_CONTROLS in config:
        raise cv.Invalid(f"{CONF_DANGER_CONTROLS} needs {CONF_BLE_CLIENT_ID}")
    return config


CONFIG_SCHEMA = cv.All(
    ble_device_base.rename_legacy_hub_id("delta_bdi"),
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(DeltaBdiListener),
            cv.Optional(CONF_BLE_CLIENT_ID): cv.use_id(ble_client.BLEClient),
            cv.Optional(CONF_CAUTION_CONTROLS, default=False): cv.boolean,
            cv.Optional(CONF_DANGER_CONTROLS): DANGER_SCHEMA,
            cv.Optional(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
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


def _hub_config_for(config: ConfigType) -> ConfigType:
    full = fv.full_config.get()
    hub_path = full.get_path_for_id(config[CONF_DELTA_BDI_ID])[:-1]
    return full.get_config_for_path(hub_path)


def final_validate_tiers(tiers: dict[str, str | tuple[str, ...]]):
    def validate(config: ConfigType) -> ConfigType:
        hub = _hub_config_for(config)
        for key, option in tiers.items():
            options = (option,) if isinstance(option, str) else option
            if key in config and not any(hub.get(o) for o in options):
                raise cv.Invalid(
                    f"{key} needs {' or '.join(options)} on the delta_bdi hub"
                )
        return config

    return validate


def danger_labels(hub_id) -> list[str]:
    for conf in CORE.config.get("delta_bdi", []):
        if conf[CONF_ID].id == hub_id.id and CONF_DANGER_CONTROLS in conf:
            actions = conf[CONF_DANGER_CONTROLS][CONF_ACTIONS]
            return [label for action in actions for label in DANGER_ACTIONS[action]]
    return []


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
            cg.add_define("USE_DELTA_BDI_WRITES")
            cg.add_define("USE_DELTA_BDI_CAUTION")
        if danger := config.get(CONF_DANGER_CONTROLS):
            cg.add_define("USE_DELTA_BDI_WRITES")
            cg.add_define("USE_DELTA_BDI_DANGER")
            for action in danger[CONF_ACTIONS]:
                cg.add_define(f"USE_DELTA_BDI_DANGER_{action.upper()}")
                if action in DANGER_GRID_CODE_ACTIONS:
                    cg.add_define("USE_DELTA_BDI_GRID_CODE")
        var = cg.new_Pvariable(config[CONF_ID])
        await cg.register_component(var, config)
        await ble_client.register_ble_node(var, config)
        if CONF_TIME_ID in config:
            clock = await cg.get_variable(config[CONF_TIME_ID])
            cg.add(var.set_clock(clock))
    else:
        var = cg.new_Pvariable(config[CONF_ID])
    await ble_device_base.register_ble_device(var, config)
