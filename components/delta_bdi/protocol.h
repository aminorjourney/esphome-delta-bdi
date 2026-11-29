#pragma once

#include <cstddef>
#include <cstdint>

// Delta BDI wire protocol: frame building, CRCs and reply parsing.
// Only this code builds frames for the inverter, so every request passes its allowlist and tier checks.

namespace esphome::delta_bdi {

static constexpr size_t MAX_FRAME = 24;
static constexpr size_t MAX_REPLY = 64;
static constexpr size_t MAX_REPLY_DATA = 48;

static constexpr uint16_t REG_RUNNING_MODE = 49949;
static constexpr uint16_t REG_SOLAR_METER_STATUS = 49989;
static constexpr uint16_t REG_GRID_METER_STATUS = 49990;
static constexpr uint16_t REG_GRID_POWER = 49991;
static constexpr uint16_t REG_SOLAR_POWER = 49992;
static constexpr uint16_t REG_BATTERY_STATUS = 49997;
static constexpr uint16_t REG_BATTERY_CHARGE_POWER = 49998;
static constexpr uint16_t REG_BATTERY_DISCHARGE_POWER = 49999;
static constexpr uint16_t REG_BATTERY_SOC = 50024;
static constexpr uint16_t REG_BATTERY_SOH = 50025;
static constexpr uint16_t REG_BATTERY_STATE = 50082;
static constexpr uint16_t REG_BATTERY_FAULTS = 46057;
static constexpr uint16_t REG_D2D_FAULTS = 40394;
static constexpr uint16_t REG_WHB_STATUS = 40481;
static constexpr uint16_t REG_CLOUD_STATE = 50519;
static constexpr uint16_t REG_UTILITY_CODE = 50032;
static constexpr uint16_t REG_LOAD_POWER = 46001;
static constexpr uint16_t REG_GRID_FREQUENCY = 40266;
static constexpr uint16_t REG_TRUCK_DC_VOLTAGE = 40383;
static constexpr uint16_t REG_TRUCK_DC_CURRENT = 40384;
static constexpr uint16_t REG_TRUCK_DC_POWER = 40397;
static constexpr uint16_t REG_DARK_START_VOLTAGE = 40343;
static constexpr uint16_t REG_INVERTER_STATE = 40377;
static constexpr uint16_t REG_OP_STATE = 40378;
static constexpr uint16_t REG_GRID_PRESENCE = 40387;
// Not read by the app. Delta's cloud reads all three, beside the D2D fault word (40394); they were zero in the
// two snapshots we have (2026-11-23, grid-tied). Published raw until a real reading identifies them.
static constexpr uint16_t REG_UNIDENTIFIED_40390 = 40390;
static constexpr uint16_t REG_UNIDENTIFIED_40392 = 40392;
static constexpr uint16_t REG_UNIDENTIFIED_40396 = 40396;

static constexpr uint16_t REG_WHB_VERSION = 40482;
static constexpr uint16_t REG_GRID_TIED_ONLY = 40492;
static constexpr uint16_t REG_BUSBAR_CAPACITY = 40494;
static constexpr uint16_t REG_D2D_VERSION = 45910;
static constexpr uint16_t REG_BMS1_VERSION = 50114;
static constexpr uint16_t REG_BMS2_VERSION = 50314;

static constexpr uint16_t REG_SELF_CONSUMPTION_START = 46550;
static constexpr uint16_t REG_SELF_CONSUMPTION_END = 46551;
static constexpr uint16_t REG_EXPORT_LIMIT = 46552;
static constexpr uint16_t REG_BACKUP_RESERVE = 46554;
static constexpr uint16_t REG_MAX_CHARGE_RATE = 46555;
static constexpr uint16_t REG_MAX_DISCHARGE_RATE = 46556;
static constexpr uint16_t REG_OPERATING_MODE = 46600;
static constexpr uint16_t REG_PROTECTION_LIMIT = 46606;
static constexpr uint16_t REG_ZERO_EXPORT = 40478;
static constexpr uint16_t REG_EMS_ENABLE = 46132;
static constexpr uint16_t REG_SYSTEM_SLEEP = 46580;
static constexpr uint16_t REG_SLEEP_SAVED = 40610;
static constexpr uint16_t REG_SOLAR_ONLY = 46607;
static constexpr uint16_t REG_DS_SHUTDOWN = 40412;
static constexpr uint16_t REG_DS_CHARGE_STATE = 40413;
static constexpr uint16_t REG_EMS_SET = 60032;
static constexpr uint16_t REG_SAVE_SYSTEM = 60030;

static constexpr uint16_t REG_HANDSHAKE = 51030;

// WHB (Whole Home Backup transfer box) status: bits 0-4 are faults; bit 6 (grid present) and bit 7 (grid relay
// closed) are normal state.
static constexpr uint32_t WHB_FAULT_MASK = 0x1F;
static constexpr uint32_t WHB_GRID_PRESENT = 0x40;
static constexpr uint32_t WHB_GRID_RELAY_CLOSED = 0x80;
static constexpr uint32_t CLOUD_CONNECTED = 0x10;

struct ReadSpec {
  uint16_t addr;
  uint8_t count;
};

struct FramedSpec {
  uint8_t cmd;
  uint8_t sub;
};

static constexpr FramedSpec FRAMED_POWER_FAULTS{121, 2};
static constexpr FramedSpec FRAMED_SAFETY_FAULTS{121, 3};
static constexpr FramedSpec FRAMED_EMS_FAULTS{1, 51};
static constexpr FramedSpec FRAMED_SYSTEM_FAULTS{120, 2};
static constexpr FramedSpec FRAMED_SERIAL{0, 9};
static constexpr FramedSpec FRAMED_KEEPALIVE{1, 1};
static constexpr FramedSpec FRAMED_SYSTEM_VERSION{120, 5};
static constexpr FramedSpec FRAMED_POWER_VERSION{121, 5};
static constexpr FramedSpec FRAMED_SAFETY_VERSION{123, 5};
static constexpr FramedSpec FRAMED_SAVE_SYSTEM{120, 9};
static constexpr uint8_t SAVE_SYSTEM_DATA = 207;

extern const ReadSpec POLL_READS[];
extern const size_t POLL_READS_COUNT;
extern const ReadSpec IDENTITY_READS[];
extern const size_t IDENTITY_READS_COUNT;
extern const FramedSpec FRAMED_IDENTITY_READS[];
extern const size_t FRAMED_IDENTITY_READS_COUNT;
extern const FramedSpec FRAMED_FAULT_READS[];
extern const size_t FRAMED_FAULT_READS_COUNT;

#ifdef USE_DELTA_BDI_GRID_CODE
// Grid-code settings as M Professional's Grid Code screen reads them (utility codes below 10). Read only.
static constexpr uint32_t GRID_CODE_UTILITY_CODE_LIMIT = 10;
static constexpr uint16_t REG_POWER_PRIORITY = 49900;
static constexpr uint16_t REG_GRID_FUNCTIONS = 49908;
static constexpr FramedSpec FRAMED_GRID_VOLTAGE{80, 10};
static constexpr uint32_t GRID_FN_FIXED_POWER = 1u << 0;
static constexpr uint32_t GRID_FN_FIXED_POWER_FACTOR = 1u << 2;
static constexpr uint32_t GRID_FN_VOLT_VAR = 1u << 3;
static constexpr uint32_t GRID_FN_FREQ_WATT = 1u << 4;
static constexpr uint32_t GRID_FN_VOLT_WATT = 1u << 10;

enum class GridCodeDecode : uint8_t { UNSIGNED, SIGNED, TRIP_TIME, FREQ_OFFSET };

struct GridCodeSetting {
  ReadSpec read;
  uint16_t divisor;
  GridCodeDecode decode;
};

static constexpr size_t GRID_CODE_SETTINGS_COUNT = 45;
extern const GridCodeSetting GRID_CODE_SETTINGS[GRID_CODE_SETTINGS_COUNT];
extern const ReadSpec GRID_CODE_OTHER_READS[];
extern const size_t GRID_CODE_OTHER_READS_COUNT;

int find_grid_code_setting(uint16_t addr);
float decode_grid_code(const GridCodeSetting &setting, uint32_t raw);
float decode_grid_voltage(const uint8_t *data, size_t len);
#endif

struct Frame {
  uint8_t data[MAX_FRAME]{};
  uint8_t len{0};
  bool empty() const { return this->len == 0; }
};

enum class ReplyKind : uint8_t { NONE, READ, WRITE_ACK, EXCEPTION, FRAMED, FRAMED_NAK };

struct Reply {
  ReplyKind kind{ReplyKind::NONE};
  uint8_t fn{0};
  uint8_t sub{0};
  uint16_t addr{0};
  uint32_t value{0};
  uint8_t data[MAX_REPLY_DATA]{};
  uint8_t data_len{0};
};

uint16_t crc16_modbus(const uint8_t *data, size_t len);
uint16_t crc16_framed(const uint8_t *data, size_t len);

const ReadSpec *find_read(uint16_t addr);
bool is_framed_read(uint8_t cmd, uint8_t sub);

Frame read_frame(uint16_t addr);
Frame framed_request(uint8_t cmd, uint8_t sub);
Frame handshake_frame();

class Reassembler {
 public:
  Reply feed(const uint8_t *chunk, size_t len);
  void reset() { this->len_ = 0; }
  size_t pending() const { return this->len_; }

 protected:
  Reply parse_framed_();
  Reply parse_modbus_();

  uint8_t buf_[MAX_REPLY]{};
  size_t len_{0};
};

enum class GridStatus : uint8_t { UNKNOWN, CONNECTED, EXPORTING, STARTING_BACKUP, ISLANDING, RECONNECTING, GRID_OFF };

static constexpr int16_t GRID_STATUS_DEADBAND_W = 50;
// Truck DC voltage idles at ~2 V when backup power isn't running; 50 V is an arbitrary threshold for "truck
// connected and supplying the bus". The register reports tenths of a volt (decivolts), so 50 V is 500.
static constexpr int16_t TRUCK_BUS_UP_DECIVOLTS = 500;

GridStatus grid_status(uint32_t whb, int16_t grid_w, int16_t truck_w, int16_t truck_decivolts);
const char *grid_status_name(GridStatus status);

const char *running_mode_name(uint32_t code);
const char *battery_state_name(uint32_t code);
const char *utility_code_name(uint32_t code);

extern const char *const FAULT_NAMES_POWER_STAGE[32];
extern const char *const FAULT_NAMES_GRID_SAFETY[32];
extern const char *const FAULT_NAMES_ENERGY_MANAGEMENT[32];
extern const char *const FAULT_NAMES_SYSTEM[32];
extern const char *const FAULT_NAMES_BATTERY[32];
extern const char *const FAULT_NAMES_TRUCK_DC[32];
extern const char *const FAULT_NAMES_BACKUP_TRANSFER[32];

size_t format_fault_bits(const char *const *names, uint32_t bits, char *out, size_t out_len);

bool is_battery_register(uint16_t addr);

static constexpr size_t VERSION_LEN = 16;
static constexpr size_t SERIAL_LEN = 24;
static constexpr size_t MODEL_LEN = 8;
static constexpr size_t FINGERPRINT_LEN = 128;

bool format_framed_version(const uint8_t *data, size_t len, char *out, size_t out_len);
bool format_d2d_version(uint32_t value, char *out, size_t out_len);
bool format_whb_version(uint32_t value, char *out, size_t out_len);
bool bms_present(uint32_t version);
bool format_serial(const uint8_t *data, size_t len, char *out, size_t out_len);
bool model_from_name(const char *name, char *out, size_t out_len);

enum class GridTie : uint8_t { UNKNOWN, BACKUP_READY, GRID_TIED_ONLY };
const char *grid_tie_name(GridTie tie);

struct Identity {
  char model[MODEL_LEN]{};
  char system[VERSION_LEN]{};
  char power[VERSION_LEN]{};
  char safety[VERSION_LEN]{};
  char d2d[VERSION_LEN]{};
  char whb[VERSION_LEN]{};
  GridTie grid_tie{GridTie::UNKNOWN};

  bool complete() const;
  void clear() { *this = Identity{}; }
};

size_t format_fingerprint(const Identity &id, char *out, size_t out_len);
bool is_known_fingerprint(const char *fingerprint);

#if defined(USE_DELTA_BDI_CAUTION) || defined(USE_DELTA_BDI_DANGER)
enum class Refusal : uint8_t {
  NONE,
  NOT_ON_ALLOWLIST,
  OUT_OF_RANGE,
  UNVERIFIED,
  STALE,
  NOT_ARMED,
  BUSY,
  GRID_NOT_CONNECTED,
  EMS_UNKNOWN,
  WRONG_SLEEP_REGISTER,
  NEEDS_EMS_ENABLED,
  NEEDS_GRID_TIED_ONLY,
  DS_STATE_UNKNOWN,
  DS_NOT_ISOLATED,
  WRONG_UTILITY_CODE,
};
const char *refusal_reason(Refusal refusal);
const char *control_name(uint16_t addr);
#endif

#ifdef USE_DELTA_BDI_CAUTION
extern const ReadSpec CONTROL_READS[];
extern const size_t CONTROL_READS_COUNT;

struct OperatingMode {
  uint8_t code;
  const char *name;
};
extern const OperatingMode OPERATING_MODES[];
extern const size_t OPERATING_MODES_COUNT;
const char *operating_mode_name(uint32_t code);
bool operating_mode_code(const char *name, uint8_t *code);

static constexpr uint32_t ACKNOWLEDGE_WINDOW_MS = 60000;

class Acknowledge {
 public:
  void arm(uint32_t now) {
    this->armed_ = true;
    this->since_ = now;
  }
  void disarm() { this->armed_ = false; }
  bool armed(uint32_t now) const { return this->armed_ && now - this->since_ < ACKNOWLEDGE_WINDOW_MS; }
  uint32_t seconds_left(uint32_t now) const {
    return this->armed(now) ? (ACKNOWLEDGE_WINDOW_MS - (now - this->since_) + 999) / 1000 : 0;
  }
  bool consume(uint32_t now) {
    bool ok = this->armed(now);
    this->armed_ = false;
    return ok;
  }

 protected:
  bool armed_{false};
  uint32_t since_{0};
};

struct WriteGate {
  bool verified{false};
  bool fresh{false};
  bool armed{false};
  bool busy{false};
  bool grid_connected{false};
  bool ems_known{false};
  bool ems_enabled{false};
  bool grid_tied_only{false};
  bool ds_known{false};
  uint32_t ds_charge_state{0};
};

bool sleep_register(bool ems_enabled, bool asleep, uint16_t *addr, int32_t *value);

Refusal check_write_value(uint16_t addr, int32_t value);
Refusal check_write(const WriteGate &gate, uint16_t addr, int32_t value);
Frame write_frame(uint16_t addr, int32_t value);
uint16_t encode_time(uint8_t hour, uint8_t minute);
#endif

#ifdef USE_DELTA_BDI_DANGER
extern const ReadSpec DANGER_READS[];
extern const size_t DANGER_READS_COUNT;

enum class StepKind : uint8_t { MODBUS, FRAMED };

struct DangerStep {
  StepKind kind;
  uint16_t addr;
  uint8_t cmd;
  uint8_t sub;
  uint16_t value;
};

static constexpr size_t MAX_DANGER_STEPS = 2;

struct DangerAction {
  const char *label;
  const char *phrase;
  DangerStep steps[MAX_DANGER_STEPS];
  uint8_t step_count;
  uint16_t check_addr;
  uint16_t check_value;
};
extern const DangerAction DANGER_ACTIONS[];
extern const size_t DANGER_ACTIONS_COUNT;
const DangerAction *find_danger_action(const char *label);

struct DangerGate {
  bool verified{false};
  bool fresh{false};
  bool grid_connected{false};
  bool busy{false};
};
Refusal check_danger(const DangerGate &gate);
Frame danger_step_frame(const DangerAction &action, size_t step);
bool step_acknowledged(const DangerStep &step, const Reply &reply);
bool step_rejected(const DangerStep &step, const Reply &reply);

static constexpr uint32_t DANGER_WINDOW_MS = 60000;
static constexpr size_t DANGER_PROMPT_LEN = 64;

enum class ChallengeResult : uint8_t { OK, NO_CHALLENGE, EXPIRED, MISMATCH };

class DangerChallenge {
 public:
  void issue(const DangerAction *action, uint16_t code, uint32_t now);
  void clear() { this->action_ = nullptr; }
  bool active(uint32_t now) const { return this->action_ != nullptr && now - this->since_ < DANGER_WINDOW_MS; }
  bool pending() const { return this->action_ != nullptr; }
  uint32_t seconds_left(uint32_t now) const {
    return this->active(now) ? (DANGER_WINDOW_MS - (now - this->since_) + 999) / 1000 : 0;
  }
  const DangerAction *action() const { return this->action_; }
  size_t expected(char *out, size_t out_len) const;
  ChallengeResult confirm(const char *typed, uint32_t now, const DangerAction **confirmed);

 protected:
  const DangerAction *action_{nullptr};
  uint16_t code_{0};
  uint32_t since_{0};
};

#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
// Only the trip times IEEE 1547a lets an installer adjust, within its limits. The shortest allowed is the default, so a
// write can only add ride-through, never make the inverter trip sooner.
static constexpr int32_t TRIP_TIME_UTILITY_CODE = 1;

struct TripTimeLimit {
  uint16_t addr;
  const char *name;
  uint16_t min_raw;
  uint16_t max_raw;
};
static constexpr size_t TRIP_TIME_LIMITS_COUNT = 7;
extern const TripTimeLimit TRIP_TIME_LIMITS[TRIP_TIME_LIMITS_COUNT];
int find_trip_time(uint16_t addr);
bool encode_trip_time(const TripTimeLimit &limit, float seconds, uint16_t *raw);

struct TripTimeAction {
  DangerAction action{};
  char label[32]{};
  char phrase[24]{};
};
bool make_trip_time_action(const TripTimeLimit &limit, uint16_t raw, TripTimeAction *out);
#endif
#endif

}  // namespace esphome::delta_bdi
