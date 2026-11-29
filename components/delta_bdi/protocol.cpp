#include "protocol.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace esphome::delta_bdi {

static constexpr uint8_t MODBUS_ADDR = 0x01;
static constexpr uint8_t FN_READ = 0x65;
static constexpr uint8_t FN_HANDSHAKE = 0x66;
static constexpr uint8_t FN_WRITE_SINGLE = 0x06;
static constexpr uint8_t FN_WRITE_MULTI = 0x10;
static constexpr uint8_t FN_EXCEPTION = 0x80;

static constexpr uint8_t STX = 0x02;
static constexpr uint8_t ENQ = 0x05;
static constexpr uint8_t ACK = 0x06;
static constexpr uint8_t NAK = 0x15;
static constexpr uint8_t ETX = 0x03;
static constexpr uint8_t FRAMED_ADDR = 0x01;
static constexpr uint8_t FRAMED_WRITE_FLAG = 0x80;

// Read allowlist: the registers Delta's M Professional app or Delta's cloud reads, with the same counts.
// Add a register only if one of them reads it; read_frame() refuses anything not listed.
const ReadSpec POLL_READS[] = {
    {REG_RUNNING_MODE, 1},         {REG_SOLAR_METER_STATUS, 1},
    {REG_SOLAR_POWER, 1},          {REG_GRID_METER_STATUS, 1},
    {REG_GRID_POWER, 1},           {REG_BATTERY_STATUS, 1},
    {REG_BATTERY_CHARGE_POWER, 1}, {REG_BATTERY_DISCHARGE_POWER, 1},
    {REG_BATTERY_SOC, 1},          {REG_BATTERY_SOH, 1},
    {REG_BATTERY_STATE, 1},        {REG_BATTERY_FAULTS, 2},
    {REG_D2D_FAULTS, 2},           {REG_WHB_STATUS, 1},
    {REG_CLOUD_STATE, 1},          {REG_UTILITY_CODE, 1},
    {REG_LOAD_POWER, 1},           {REG_GRID_FREQUENCY, 1},
    {REG_TRUCK_DC_VOLTAGE, 1},     {REG_TRUCK_DC_CURRENT, 1},
    {REG_TRUCK_DC_POWER, 1},       {REG_DARK_START_VOLTAGE, 1},
    {REG_INVERTER_STATE, 1},       {REG_OP_STATE, 1},
    {REG_GRID_PRESENCE, 1},        {REG_UNIDENTIFIED_40390, 2},
    {REG_UNIDENTIFIED_40392, 2},   {REG_UNIDENTIFIED_40396, 1},
};
const size_t POLL_READS_COUNT = sizeof(POLL_READS) / sizeof(POLL_READS[0]);

const ReadSpec IDENTITY_READS[] = {
    {REG_D2D_VERSION, 2},     {REG_WHB_VERSION, 2},  {REG_GRID_TIED_ONLY, 1},
    {REG_BUSBAR_CAPACITY, 1}, {REG_BMS1_VERSION, 2}, {REG_BMS2_VERSION, 2},
};
const size_t IDENTITY_READS_COUNT = sizeof(IDENTITY_READS) / sizeof(IDENTITY_READS[0]);

#ifdef USE_DELTA_BDI_DANGER
const ReadSpec DANGER_READS[] = {
    {REG_ZERO_EXPORT, 1},
#ifndef USE_DELTA_BDI_CAUTION
    {REG_EMS_ENABLE, 1},
#endif
};
const size_t DANGER_READS_COUNT = sizeof(DANGER_READS) / sizeof(DANGER_READS[0]);
#endif

#ifdef USE_DELTA_BDI_CAUTION
const ReadSpec CONTROL_READS[] = {
    {REG_OPERATING_MODE, 2},         {REG_BACKUP_RESERVE, 1},       {REG_PROTECTION_LIMIT, 1},
    {REG_EXPORT_LIMIT, 1},           {REG_MAX_CHARGE_RATE, 1},      {REG_MAX_DISCHARGE_RATE, 1},
    {REG_SELF_CONSUMPTION_START, 1}, {REG_SELF_CONSUMPTION_END, 1}, {REG_EMS_ENABLE, 1},
    {REG_SYSTEM_SLEEP, 1},           {REG_SLEEP_SAVED, 1},          {REG_SOLAR_ONLY, 1},
    {REG_DS_CHARGE_STATE, 1},
};
const size_t CONTROL_READS_COUNT = sizeof(CONTROL_READS) / sizeof(CONTROL_READS[0]);
#endif

const FramedSpec FRAMED_IDENTITY_READS[] = {
    FRAMED_SYSTEM_VERSION,
    FRAMED_POWER_VERSION,
    FRAMED_SAFETY_VERSION,
};
const size_t FRAMED_IDENTITY_READS_COUNT = sizeof(FRAMED_IDENTITY_READS) / sizeof(FRAMED_IDENTITY_READS[0]);

static const uint16_t BATTERY_REGISTERS[] = {
    REG_BATTERY_STATUS, REG_BATTERY_CHARGE_POWER, REG_BATTERY_DISCHARGE_POWER, REG_BATTERY_SOC,
    REG_BATTERY_SOH,    REG_BATTERY_STATE,        REG_BATTERY_FAULTS,
};

// Fingerprints (model and firmware) on which writes have been tested, by writing a value and restoring it with
// read-back. Any other fingerprint, including one changed by a firmware update, stays read-only.
static const char *const KNOWN_FINGERPRINTS[] = {
    "E4_BDI sys 1.1.37 pwr N/A safety N/A d2d 1.1.6 whb 0.1.0.9 backup-ready",
};

const FramedSpec FRAMED_FAULT_READS[] = {
    FRAMED_POWER_FAULTS,
    FRAMED_SAFETY_FAULTS,
    FRAMED_EMS_FAULTS,
    FRAMED_SYSTEM_FAULTS,
};
const size_t FRAMED_FAULT_READS_COUNT = sizeof(FRAMED_FAULT_READS) / sizeof(FRAMED_FAULT_READS[0]);

static const FramedSpec FRAMED_OTHER_READS[] = {
    FRAMED_SERIAL,       FRAMED_KEEPALIVE, FRAMED_SYSTEM_VERSION, FRAMED_POWER_VERSION, FRAMED_SAFETY_VERSION,
#ifdef USE_DELTA_BDI_GRID_CODE
    FRAMED_GRID_VOLTAGE,
#endif
};

#ifdef USE_DELTA_BDI_GRID_CODE
// Scale, sign and special encodings as M Professional (1.4.34) decodes them.
const GridCodeSetting GRID_CODE_SETTINGS[GRID_CODE_SETTINGS_COUNT] = {
    {{50033, 1}, 100, GridCodeDecode::UNSIGNED},     // synchronisation time, s
    {{50034, 1}, 10, GridCodeDecode::UNSIGNED},      // sync voltage low, %
    {{50035, 1}, 10, GridCodeDecode::UNSIGNED},      // sync voltage high, %
    {{50036, 1}, 100, GridCodeDecode::UNSIGNED},     // sync frequency low, Hz
    {{50037, 1}, 100, GridCodeDecode::UNSIGNED},     // sync frequency high, Hz
    {{49906, 1}, 10, GridCodeDecode::UNSIGNED},      // soft start ramp, %/min
    {{49901, 1}, 10, GridCodeDecode::UNSIGNED},      // normal ramp, %/min
    {{41616, 1}, 1, GridCodeDecode::UNSIGNED},       // OV2 voltage, %
    {{41613, 1}, 100, GridCodeDecode::UNSIGNED},     // OV2 time, s
    {{41618, 1}, 1, GridCodeDecode::UNSIGNED},       // OV1 voltage, %
    {{41617, 1}, 100, GridCodeDecode::UNSIGNED},     // OV1 time, s
    {{41226, 1}, 1, GridCodeDecode::UNSIGNED},       // UV1 voltage, %
    {{41225, 1}, 100, GridCodeDecode::UNSIGNED},     // UV1 time, s
    {{41222, 1}, 1, GridCodeDecode::UNSIGNED},       // UV2 voltage, %
    {{41221, 1}, 100, GridCodeDecode::UNSIGNED},     // UV2 time, s
    {{41218, 1}, 1, GridCodeDecode::UNSIGNED},       // UV3 voltage, %
    {{41217, 1}, 100, GridCodeDecode::UNSIGNED},     // UV3 time, s
    {{44014, 1}, 100, GridCodeDecode::UNSIGNED},     // OF2 frequency, Hz
    {{44013, 1}, 100, GridCodeDecode::TRIP_TIME},    // OF2 time, s
    {{44018, 1}, 100, GridCodeDecode::UNSIGNED},     // OF1 frequency, Hz
    {{44017, 1}, 100, GridCodeDecode::TRIP_TIME},    // OF1 time, s
    {{43618, 1}, 100, GridCodeDecode::UNSIGNED},     // UF1 frequency, Hz
    {{43617, 1}, 100, GridCodeDecode::TRIP_TIME},    // UF1 time, s
    {{43614, 1}, 100, GridCodeDecode::UNSIGNED},     // UF2 frequency, Hz
    {{43613, 1}, 100, GridCodeDecode::TRIP_TIME},    // UF2 time, s
    {{40611, 1}, 10, GridCodeDecode::SIGNED},        // fixed power limit, %
    {{41091, 1}, 100, GridCodeDecode::FREQ_OFFSET},  // freq-watt start, Hz
    {{41092, 1}, 100, GridCodeDecode::FREQ_OFFSET},  // freq-watt stop, Hz
    {{41090, 1}, 10, GridCodeDecode::UNSIGNED},      // freq-watt gradient, %/Hz
    {{49913, 1}, 10, GridCodeDecode::UNSIGNED},      // freq-watt response time, s
    {{42416, 1}, 10, GridCodeDecode::UNSIGNED},      // volt-watt V1, %
    {{42417, 1}, 10, GridCodeDecode::SIGNED},        // volt-watt P1, %
    {{42418, 1}, 10, GridCodeDecode::UNSIGNED},      // volt-watt V2, %
    {{42419, 1}, 10, GridCodeDecode::SIGNED},        // volt-watt P2, %
    {{49912, 1}, 10, GridCodeDecode::UNSIGNED},      // volt-watt response time, s
    {{40616, 1}, 1000, GridCodeDecode::SIGNED},      // fixed power factor
    {{40714, 1}, 10, GridCodeDecode::UNSIGNED},      // volt-var V1, %
    {{40715, 1}, 10, GridCodeDecode::SIGNED},        // volt-var Q1, %
    {{40716, 1}, 10, GridCodeDecode::UNSIGNED},      // volt-var V2, %
    {{40717, 1}, 10, GridCodeDecode::SIGNED},        // volt-var Q2, %
    {{40718, 1}, 10, GridCodeDecode::UNSIGNED},      // volt-var V3, %
    {{40719, 1}, 10, GridCodeDecode::SIGNED},        // volt-var Q3, %
    {{40720, 1}, 10, GridCodeDecode::UNSIGNED},      // volt-var V4, %
    {{40721, 1}, 10, GridCodeDecode::SIGNED},        // volt-var Q4, %
    {{40762, 1}, 10, GridCodeDecode::UNSIGNED},      // volt-var response time, s
};

const ReadSpec GRID_CODE_OTHER_READS[] = {{REG_GRID_FUNCTIONS, 2}, {REG_POWER_PRIORITY, 1}};
const size_t GRID_CODE_OTHER_READS_COUNT = sizeof(GRID_CODE_OTHER_READS) / sizeof(GRID_CODE_OTHER_READS[0]);

int find_grid_code_setting(uint16_t addr) {
  for (size_t i = 0; i < GRID_CODE_SETTINGS_COUNT; i++) {
    if (GRID_CODE_SETTINGS[i].read.addr == addr)
      return int(i);
  }
  return -1;
}

// Frequency trip times count 0.01 s up to a raw 60000 (600 s), then 0.1 s per step above it.
float decode_grid_code(const GridCodeSetting &setting, uint32_t raw) {
  uint16_t u = raw & 0xFFFF;
  auto s = static_cast<int16_t>(u);
  switch (setting.decode) {
    case GridCodeDecode::SIGNED:
      return float(s) / setting.divisor;
    case GridCodeDecode::TRIP_TIME:
      return u <= 60000 ? u / 100.0f : ((u - 60000) * 10 + 60000) / 100.0f;
    case GridCodeDecode::FREQ_OFFSET:
      return 60.0f + float(s) / setting.divisor;
    default:
      return float(u) / setting.divisor;
  }
}

float decode_grid_voltage(const uint8_t *data, size_t len) {
  if (len < 1)
    return NAN;
  if (data[0] == 15)
    return 208.0f;
  if (data[0] == 17)
    return 240.0f;
  return NAN;
}
#endif

static uint16_t crc16_a001(uint16_t crc, const uint8_t *data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++)
      crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}

uint16_t crc16_modbus(const uint8_t *data, size_t len) { return crc16_a001(0xFFFF, data, len); }

uint16_t crc16_framed(const uint8_t *data, size_t len) { return crc16_a001(0x0000, data, len); }

const ReadSpec *find_read(uint16_t addr) {
  for (const auto &r : POLL_READS) {
    if (r.addr == addr)
      return &r;
  }
  for (const auto &r : IDENTITY_READS) {
    if (r.addr == addr)
      return &r;
  }
#ifdef USE_DELTA_BDI_CAUTION
  for (const auto &r : CONTROL_READS) {
    if (r.addr == addr)
      return &r;
  }
#endif
#ifdef USE_DELTA_BDI_DANGER
  for (const auto &r : DANGER_READS) {
    if (r.addr == addr)
      return &r;
  }
#endif
#ifdef USE_DELTA_BDI_GRID_CODE
  int i = find_grid_code_setting(addr);
  if (i >= 0)
    return &GRID_CODE_SETTINGS[i].read;
  for (const auto &r : GRID_CODE_OTHER_READS) {
    if (r.addr == addr)
      return &r;
  }
#endif
  return nullptr;
}

bool is_framed_read(uint8_t cmd, uint8_t sub) {
  for (const auto &l : FRAMED_FAULT_READS) {
    if (l.cmd == cmd && l.sub == sub)
      return true;
  }
  for (const auto &l : FRAMED_OTHER_READS) {
    if (l.cmd == cmd && l.sub == sub)
      return true;
  }
  return false;
}

static void push(Frame &f, uint8_t b) { f.data[f.len++] = b; }

static void push_modbus_crc(Frame &f) {
  uint16_t crc = crc16_modbus(f.data, f.len);
  push(f, crc & 0xFF);
  push(f, crc >> 8);
}

Frame read_frame(uint16_t addr) {
  Frame f;
  const ReadSpec *spec = find_read(addr);
  if (spec == nullptr)
    return f;
  push(f, MODBUS_ADDR);
  push(f, FN_READ);
  push(f, addr >> 8);
  push(f, addr & 0xFF);
  push(f, 0x00);
  push(f, spec->count);
  push_modbus_crc(f);
  return f;
}

Frame framed_request(uint8_t cmd, uint8_t sub) {
  Frame f;
  if (!is_framed_read(cmd, sub))
    return f;
  push(f, STX);
  push(f, ENQ);
  push(f, FRAMED_ADDR);
  push(f, 0x02);
  push(f, cmd);
  push(f, sub);
  uint16_t crc = crc16_framed(f.data + 1, f.len - 1);
  push(f, crc & 0xFF);
  push(f, crc >> 8);
  push(f, ETX);
  return f;
}

Frame handshake_frame() {
  Frame f;
  push(f, MODBUS_ADDR);
  push(f, FN_HANDSHAKE);
  push(f, REG_HANDSHAKE >> 8);
  push(f, REG_HANDSHAKE & 0xFF);
  push(f, 0x00);
  push(f, 0x01);
  push_modbus_crc(f);
  return f;
}

Reply Reassembler::feed(const uint8_t *chunk, size_t len) {
  if (this->len_ + len > MAX_REPLY) {
    this->len_ = 0;
    return {};
  }
  std::memcpy(this->buf_ + this->len_, chunk, len);
  this->len_ += len;
  if (this->len_ == 0)
    return {};
  if (this->buf_[0] == STX)
    return this->parse_framed_();
  if (this->buf_[0] == MODBUS_ADDR)
    return this->parse_modbus_();
  this->len_ = 0;
  return {};
}

// Framed reply: 02 ACK(06)|NAK(15) 01 LEN CMD SUB DATA... CRClo CRChi 03. LEN counts CMD, SUB and DATA; the CRC
// covers the ACK/NAK byte through the end of DATA.
Reply Reassembler::parse_framed_() {
  Reply r;
  if (this->len_ < 4)
    return r;
  uint8_t body = this->buf_[3];
  size_t need = size_t(body) + 7;
  if (body < 2 || need > MAX_REPLY) {
    this->len_ = 0;
    return r;
  }
  if (this->len_ < need)
    return r;
  uint16_t crc = crc16_framed(this->buf_ + 1, need - 4);
  bool ok = this->len_ == need && this->buf_[need - 1] == ETX &&
            crc == uint16_t(this->buf_[need - 3] | (this->buf_[need - 2] << 8)) &&
            (this->buf_[1] == ACK || this->buf_[1] == NAK);
  if (ok) {
    r.kind = this->buf_[1] == NAK ? ReplyKind::FRAMED_NAK : ReplyKind::FRAMED;
    r.fn = this->buf_[4];
    r.sub = this->buf_[5];
    size_t n = need - 9;
    if (n > MAX_REPLY_DATA)
      n = MAX_REPLY_DATA;
    std::memcpy(r.data, this->buf_ + 6, n);
    r.data_len = n;
    for (size_t i = 0; i < n && i < 4; i++)
      r.value = (r.value << 8) | r.data[i];
  }
  this->len_ = 0;
  return r;
}

// Modbus replies. 0x65 read: 01 65 ADDRhi ADDRlo 00 COUNT BYTES DATA... CRClo CRChi (echoes the request, then data).
// 0x06/0x10 write: 8-byte echo. Exception: 01 FN|80 CODE CRClo CRChi. Write and exception replies follow standard
// Modbus and are not yet confirmed on the E4_BDI.
Reply Reassembler::parse_modbus_() {
  Reply r;
  if (this->len_ < 2)
    return r;
  uint8_t fn = this->buf_[1];
  size_t need;
  if (fn == FN_READ) {
    if (this->len_ < 7)
      return r;
    uint8_t bytes = this->buf_[6];
    if (bytes > 8 || bytes != this->buf_[5] * 2) {
      this->len_ = 0;
      return r;
    }
    need = size_t(bytes) + 9;
  } else if (fn == FN_WRITE_SINGLE || fn == FN_WRITE_MULTI) {
    need = 8;
  } else if (fn & FN_EXCEPTION) {
    need = 5;
  } else {
    this->len_ = 0;
    return r;
  }
  if (this->len_ < need)
    return r;
  bool ok = this->len_ == need &&
            crc16_modbus(this->buf_, need - 2) == uint16_t(this->buf_[need - 2] | (this->buf_[need - 1] << 8));
  if (ok) {
    r.fn = fn;
    if (fn == FN_READ) {
      r.kind = ReplyKind::READ;
      r.addr = uint16_t(this->buf_[2] << 8 | this->buf_[3]);
      r.data_len = this->buf_[6];
      std::memcpy(r.data, this->buf_ + 7, r.data_len);
      for (size_t i = 0; i < r.data_len; i++)
        r.value = (r.value << 8) | r.data[i];
    } else if (fn & FN_EXCEPTION) {
      r.kind = ReplyKind::EXCEPTION;
      r.value = this->buf_[2];
    } else {
      r.kind = ReplyKind::WRITE_ACK;
      r.addr = uint16_t(this->buf_[2] << 8 | this->buf_[3]);
      r.value = uint16_t(this->buf_[4] << 8 | this->buf_[5]);
    }
  }
  this->len_ = 0;
  return r;
}

// Grid status from the WHB flags and power flow. While the truck powers the house it stays Islanding, even once
// the grid returns: the inverter waits for a stable grid before reconnecting. "Starting backup" is expected
// behaviour still to be tested in a real power outage.
GridStatus grid_status(uint32_t whb, int16_t grid_w, int16_t truck_w, int16_t truck_decivolts) {
  bool present = whb & WHB_GRID_PRESENT;
  bool closed = whb & WHB_GRID_RELAY_CLOSED;
  bool truck_powering = truck_w > GRID_STATUS_DEADBAND_W || truck_w < -GRID_STATUS_DEADBAND_W;
  if (present && closed)
    return grid_w < -GRID_STATUS_DEADBAND_W ? GridStatus::EXPORTING : GridStatus::CONNECTED;
  if (closed)
    return GridStatus::UNKNOWN;
  if (truck_powering)
    return GridStatus::ISLANDING;
  if (present)
    return GridStatus::RECONNECTING;
  return truck_decivolts > TRUCK_BUS_UP_DECIVOLTS ? GridStatus::STARTING_BACKUP : GridStatus::GRID_OFF;
}

const char *grid_status_name(GridStatus status) {
  switch (status) {
    case GridStatus::CONNECTED:
      return "Connected";
    case GridStatus::EXPORTING:
      return "Exporting";
    case GridStatus::STARTING_BACKUP:
      return "Starting backup";
    case GridStatus::ISLANDING:
      return "Islanding";
    case GridStatus::RECONNECTING:
      return "Reconnecting";
    case GridStatus::GRID_OFF:
      return "Grid off";
    default:
      return "Unknown";
  }
}

const char *running_mode_name(uint32_t code) {
  static const char *const NAMES[] = {"Unknown",     "Self Consumption", "Limited Export",
                                      "Time of Use", "Solar Only",       "Discharge",
                                      "Backup",      "Solar Charge",     "Max Self Consumption"};
  return code < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[code] : nullptr;
}

const char *battery_state_name(uint32_t code) {
  switch (code) {
    case 0:
      return "Offline";
    case 1:
      return "Standby";
    case 3:
      return "Enabled";
    case 5:
      return "Fault";
    case 10:
      return "Sleep";
    default:
      return nullptr;
  }
}

const char *utility_code_name(uint32_t code) {
  static const char *const NAMES[] = {"IEEE 1547",
                                      "IEEE 1547a",
                                      "CA Rule 21",
                                      "Hawaii/Oahu/Maui",
                                      "Molokai/Lanai",
                                      "Puerto Rico",
                                      "New England",
                                      "NYSEG",
                                      nullptr,
                                      "Kauai",
                                      "IEEE 1547-2018",
                                      "IEEE 1547-2018 HECO",
                                      "IEEE 1547-2018 NY",
                                      "IEEE 1547-2018 BGE",
                                      "IEEE 1547-2018 PE",
                                      "IEEE 1547-2018 PHI",
                                      nullptr,
                                      "IEEE 1547-2018 NY ORU",
                                      nullptr,
                                      "IEEE 1547-2018 RPU",
                                      "IEEE 1547-2018 Ameren",
                                      "IEEE 1547-2018 Sawnee EMC"};
  return code < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[code] : nullptr;
}

// Fault text: "None", or the names of the set bits, comma-separated; unnamed bits show as "Unknown fault (bit N)".
size_t format_fault_bits(const char *const *names, uint32_t bits, char *out, size_t out_len) {
  if (out_len == 0)
    return 0;
  if (bits == 0)
    return std::snprintf(out, out_len, "None");
  size_t n = 0;
  out[0] = '\0';
  for (int b = 0; b < 32 && n + 1 < out_len; b++) {
    if (!(bits & (1u << b)))
      continue;
    const char *sep = n == 0 ? "" : ", ";
    const char *name = names != nullptr ? names[b] : nullptr;
    int w = name != nullptr ? std::snprintf(out + n, out_len - n, "%s%s", sep, name)
                            : std::snprintf(out + n, out_len - n, "%sUnknown fault (bit %d)", sep, b);
    if (w < 0)
      break;
    n += size_t(w);
  }
  return n < out_len ? n : out_len - 1;
}

bool is_battery_register(uint16_t addr) {
  for (uint16_t reg : BATTERY_REGISTERS) {
    if (reg == addr)
      return true;
  }
  return false;
}

static const char *const NOT_REPORTED = "N/A";

bool format_framed_version(const uint8_t *data, size_t len, char *out, size_t out_len) {
  if (len < 3)
    return false;
  std::snprintf(out, out_len, "%u.%u.%u", data[0], data[1], data[2]);
  return true;
}

// D2D (truck DC-DC converter) version, in the app's byte order: 4th byte, then 1st, then 2nd. All 0xFF means the
// inverter doesn't report it.
bool format_d2d_version(uint32_t value, char *out, size_t out_len) {
  if (value == 0xFFFFFFFF) {
    std::snprintf(out, out_len, "%s", NOT_REPORTED);
  } else {
    std::snprintf(out, out_len, "%u.%u.%u", unsigned(value & 0xFF), unsigned(value >> 24),
                  unsigned((value >> 16) & 0xFF));
  }
  return true;
}

bool format_whb_version(uint32_t value, char *out, size_t out_len) {
  if (value == 0 || value == 0xFFFFFFFF) {
    std::snprintf(out, out_len, "%s", NOT_REPORTED);
  } else {
    std::snprintf(out, out_len, "%u.%u.%u.%u", unsigned(value >> 24), unsigned((value >> 16) & 0xFF),
                  unsigned((value >> 8) & 0xFF), unsigned(value & 0xFF));
  }
  return true;
}

bool bms_present(uint32_t version) { return version != 0 && version != 0xFFFFFFFF; }

bool format_serial(const uint8_t *data, size_t len, char *out, size_t out_len) {
  if (len == 0 || len + 1 > out_len)
    return false;
  for (size_t i = 0; i < len; i++) {
    if (data[i] < 0x20 || data[i] > 0x7E)
      return false;
    out[i] = char(data[i]);
  }
  out[len] = '\0';
  return true;
}

// The advertised name also carries the serial number, so keep only the model prefix.
bool model_from_name(const char *name, char *out, size_t out_len) {
  static const char *const MODELS[] = {"E4_BDI", "E6_BDI", "E8_BDI", "E10_BDI"};
  for (const char *model : MODELS) {
    size_t n = std::strlen(model);
    if (std::strncmp(name, model, n) == 0 && n < out_len) {
      std::memcpy(out, model, n + 1);
      return true;
    }
  }
  return false;
}

const char *grid_tie_name(GridTie tie) {
  switch (tie) {
    case GridTie::BACKUP_READY:
      return "Backup Ready";
    case GridTie::GRID_TIED_ONLY:
      return "Grid-Tied Only";
    default:
      return "Unknown";
  }
}

bool Identity::complete() const {
  return this->model[0] != '\0' && this->system[0] != '\0' && this->power[0] != '\0' && this->safety[0] != '\0' &&
         this->d2d[0] != '\0' && this->whb[0] != '\0' && this->grid_tie != GridTie::UNKNOWN;
}

size_t format_fingerprint(const Identity &id, char *out, size_t out_len) {
  if (out_len == 0)
    return 0;
  if (!id.complete()) {
    out[0] = '\0';
    return 0;
  }
  int n = std::snprintf(out, out_len, "%s sys %s pwr %s safety %s d2d %s whb %s %s", id.model, id.system, id.power,
                        id.safety, id.d2d, id.whb,
                        id.grid_tie == GridTie::GRID_TIED_ONLY ? "grid-tied-only" : "backup-ready");
  if (n < 0) {
    out[0] = '\0';
    return 0;
  }
  return size_t(n) < out_len ? size_t(n) : out_len - 1;
}

bool is_known_fingerprint(const char *fingerprint) {
  if (fingerprint == nullptr || fingerprint[0] == '\0')
    return false;
  for (const char *known : KNOWN_FINGERPRINTS) {
    if (known != nullptr && std::strcmp(known, fingerprint) == 0)
      return true;
  }
  return false;
}

#ifdef USE_DELTA_BDI_CAUTION
// The modes the app can set. TOU Scheduler (24, 25, 88) is left out: it runs on schedule tables the Caution tier
// doesn't write.
const OperatingMode OPERATING_MODES[] = {
    {2, "Self-Consumption"},
    {4, "Charge Excess Solar"},
    {8, "Solar Only Backup"},
    {16, "Discharge TOU"},
    {32, "Discharge Limit"},
    {20, "Charge Excess Solar + Discharge TOU"},
    {36, "Charge Excess Solar + Discharge Limit"},
    {40, "Solar Only Backup + Discharge Limit"},
};
const size_t OPERATING_MODES_COUNT = sizeof(OPERATING_MODES) / sizeof(OPERATING_MODES[0]);

const char *operating_mode_name(uint32_t code) {
  for (const auto &m : OPERATING_MODES) {
    if (m.code == code)
      return m.name;
  }
  return nullptr;
}

bool operating_mode_code(const char *name, uint8_t *code) {
  for (const auto &m : OPERATING_MODES) {
    if (std::strcmp(m.name, name) == 0) {
      *code = m.code;
      return true;
    }
  }
  return false;
}

uint16_t encode_time(uint8_t hour, uint8_t minute) { return uint16_t(hour) << 8 | minute; }

static bool valid_time(int32_t value) { return value >= 0 && (value >> 8) < 24 && (value & 0xFF) < 60; }

// As the app does: these are sent as typed, checked only to fit a signed 16-bit register.
static constexpr int32_t INT16_LOW = -32768;
static constexpr int32_t INT16_HIGH = 32767;

Refusal check_write_value(uint16_t addr, int32_t value) {
  switch (addr) {
    case REG_OPERATING_MODE:
      return operating_mode_name(value) != nullptr ? Refusal::NONE : Refusal::OUT_OF_RANGE;
    case REG_BACKUP_RESERVE:
    case REG_PROTECTION_LIMIT:
    case REG_EXPORT_LIMIT:
    case REG_MAX_CHARGE_RATE:
    case REG_MAX_DISCHARGE_RATE:
      return value >= INT16_LOW && value <= INT16_HIGH ? Refusal::NONE : Refusal::OUT_OF_RANGE;
    case REG_SELF_CONSUMPTION_START:
    case REG_SELF_CONSUMPTION_END:
      return valid_time(value) ? Refusal::NONE : Refusal::OUT_OF_RANGE;
    case REG_SYSTEM_SLEEP:
    case REG_SLEEP_SAVED:
    case REG_SOLAR_ONLY:
      return value == 0 || value == 1 ? Refusal::NONE : Refusal::OUT_OF_RANGE;
    case REG_DS_SHUTDOWN:
      return value == 1 ? Refusal::NONE : Refusal::OUT_OF_RANGE;
    default:
      return Refusal::NOT_ON_ALLOWLIST;
  }
}

// Every condition a write must pass.
Refusal check_write(const WriteGate &gate, uint16_t addr, int32_t value) {
  Refusal r = check_write_value(addr, value);
  if (r != Refusal::NONE)
    return r;
  if (!gate.verified)
    return Refusal::UNVERIFIED;
  if (!gate.fresh)
    return Refusal::STALE;
  if (!gate.armed && addr != REG_DS_SHUTDOWN)
    return Refusal::NOT_ARMED;
  if (gate.busy)
    return Refusal::BUSY;
  if (!gate.grid_connected && addr != REG_DS_SHUTDOWN)
    return Refusal::GRID_NOT_CONNECTED;
  if (addr == REG_SYSTEM_SLEEP || addr == REG_SLEEP_SAVED || addr == REG_SOLAR_ONLY) {
    if (!gate.ems_known)
      return Refusal::EMS_UNKNOWN;
    if (addr == REG_SYSTEM_SLEEP && !gate.ems_enabled)
      return Refusal::WRONG_SLEEP_REGISTER;
    if (addr == REG_SLEEP_SAVED && gate.ems_enabled)
      return Refusal::WRONG_SLEEP_REGISTER;
    if (addr == REG_SOLAR_ONLY && !gate.ems_enabled)
      return Refusal::NEEDS_EMS_ENABLED;
  }
  if (addr == REG_SOLAR_ONLY && value == 0 && !gate.grid_tied_only)
    return Refusal::NEEDS_GRID_TIED_ONLY;
  if (addr == REG_DS_SHUTDOWN) {
    if (!gate.ds_known)
      return Refusal::DS_STATE_UNKNOWN;
    if (gate.ds_charge_state != 0)
      return Refusal::DS_NOT_ISOLATED;
  }
  return Refusal::NONE;
}

// Sleep uses the register the app picks: 46580 (1 = asleep) with EMS enabled, or 40610 with EMS disabled, which is
// inverted (0 = asleep) and kept across restarts.
bool sleep_register(bool ems_enabled, bool asleep, uint16_t *addr, int32_t *value) {
  *addr = ems_enabled ? REG_SYSTEM_SLEEP : REG_SLEEP_SAVED;
  *value = ems_enabled ? (asleep ? 1 : 0) : (asleep ? 0 : 1);
  return true;
}

static constexpr uint8_t FN_WRITE_BYTES_PER_REG = 2;

Frame write_frame(uint16_t addr, int32_t value) {
  Frame f;
  if (check_write_value(addr, value) != Refusal::NONE)
    return f;
  auto v = static_cast<uint32_t>(value);
  push(f, MODBUS_ADDR);
  if (addr == REG_OPERATING_MODE) {
    push(f, FN_WRITE_MULTI);
    push(f, addr >> 8);
    push(f, addr & 0xFF);
    push(f, 0x00);
    push(f, 0x02);
    push(f, 2 * FN_WRITE_BYTES_PER_REG);
    push(f, v >> 24);
    push(f, (v >> 16) & 0xFF);
    push(f, (v >> 8) & 0xFF);
    push(f, v & 0xFF);
  } else {
    push(f, FN_WRITE_SINGLE);
    push(f, addr >> 8);
    push(f, addr & 0xFF);
    push(f, (v >> 8) & 0xFF);
    push(f, v & 0xFF);
  }
  push_modbus_crc(f);
  return f;
}
#endif

#if defined(USE_DELTA_BDI_CAUTION) || defined(USE_DELTA_BDI_DANGER)
const char *control_name(uint16_t addr) {
  switch (addr) {
    case REG_OPERATING_MODE:
      return "operating mode";
    case REG_BACKUP_RESERVE:
      return "backup reserve";
    case REG_PROTECTION_LIMIT:
      return "protection limit";
    case REG_EXPORT_LIMIT:
      return "export limit";
    case REG_MAX_CHARGE_RATE:
      return "max charge rate";
    case REG_MAX_DISCHARGE_RATE:
      return "max discharge rate";
    case REG_SELF_CONSUMPTION_START:
      return "self-consumption start";
    case REG_SELF_CONSUMPTION_END:
      return "self-consumption end";
    case REG_SYSTEM_SLEEP:
    case REG_SLEEP_SAVED:
      return "sleep mode";
    case REG_SOLAR_ONLY:
      return "solar only";
    case REG_DS_SHUTDOWN:
      return "Dark Start Battery shutdown";
    case REG_ZERO_EXPORT:
      return "zero export";
    case REG_UTILITY_CODE:
      return "utility code";
    case REG_EMS_ENABLE:
    case REG_EMS_SET:
      return "EMS";
    default:
      return "register";
  }
}

const char *refusal_reason(Refusal refusal) {
  switch (refusal) {
    case Refusal::NONE:
      return "allowed";
    case Refusal::NOT_ON_ALLOWLIST:
      return "register is not on the write allowlist";
    case Refusal::OUT_OF_RANGE:
      return "value is out of range";
    case Refusal::UNVERIFIED:
      return "inverter fingerprint is not verified";
    case Refusal::STALE:
      return "inverter data is stale";
    case Refusal::NOT_ARMED:
      return "Acknowledge risk is not on";
    case Refusal::BUSY:
      return "another write is in progress";
    case Refusal::GRID_NOT_CONNECTED:
      return "grid status is not Connected";
    case Refusal::EMS_UNKNOWN:
      return "EMS state (46132) has not been read yet";
    case Refusal::WRONG_SLEEP_REGISTER:
      return "this sleep register does not apply with the current EMS state";
    case Refusal::NEEDS_EMS_ENABLED:
      return "Solar Only needs EMS enabled";
    case Refusal::NEEDS_GRID_TIED_ONLY:
      return "Solar Only can only be turned off on a Grid-Tied Only system";
    case Refusal::DS_STATE_UNKNOWN:
      return "Dark Start Battery state (40413) has not been read yet";
    case Refusal::DS_NOT_ISOLATED:
      return "turn off the AC breaker and DC switch first";
    case Refusal::WRONG_UTILITY_CODE:
      return "utility code is not IEEE 1547a";
    default:
      return "refused";
  }
}
#endif

#ifdef USE_DELTA_BDI_DANGER
// Danger actions. Each is compiled in only when listed under danger_controls.actions. Zero export can be a condition of
// the utility's interconnection approval.
// Each utility code is its own Danger action: write 50032, then SaveSystem, as the app does, checked by reading
// 50032 back.
#define UTILITY_CODE_ACTION(code, name) \
  { \
    "Set utility code: " name, "UTILITY CODE " #code, \
        {{StepKind::MODBUS, REG_UTILITY_CODE, 0, 0, code}, \
         {StepKind::FRAMED, 0, FRAMED_SAVE_SYSTEM.cmd, FRAMED_SAVE_SYSTEM.sub, SAVE_SYSTEM_DATA}}, \
        2, REG_UTILITY_CODE, code \
  }

const DangerAction DANGER_ACTIONS[] = {
#ifdef USE_DELTA_BDI_DANGER_ZERO_EXPORT
    {"Enable zero export", "ZERO EXPORT ON", {{StepKind::MODBUS, REG_ZERO_EXPORT, 0, 0, 1}}, 1, REG_ZERO_EXPORT, 1},
    {"Disable zero export", "ZERO EXPORT OFF", {{StepKind::MODBUS, REG_ZERO_EXPORT, 0, 0, 0}}, 1, REG_ZERO_EXPORT, 0},
#endif
#ifdef USE_DELTA_BDI_DANGER_UTILITY_CODE
    UTILITY_CODE_ACTION(0, "IEEE 1547"),
    UTILITY_CODE_ACTION(1, "IEEE 1547a"),
    UTILITY_CODE_ACTION(2, "CA Rule 21"),
    UTILITY_CODE_ACTION(3, "Hawaii/Oahu/Maui"),
    UTILITY_CODE_ACTION(4, "Molokai/Lanai"),
    UTILITY_CODE_ACTION(5, "Puerto Rico"),
    UTILITY_CODE_ACTION(6, "New England"),
    UTILITY_CODE_ACTION(7, "NYSEG"),
    UTILITY_CODE_ACTION(9, "Kauai"),
    UTILITY_CODE_ACTION(10, "IEEE 1547-2018"),
    UTILITY_CODE_ACTION(11, "IEEE 1547-2018 HECO"),
    UTILITY_CODE_ACTION(12, "IEEE 1547-2018 NY"),
    UTILITY_CODE_ACTION(13, "IEEE 1547-2018 BGE"),
    UTILITY_CODE_ACTION(14, "IEEE 1547-2018 PE"),
    UTILITY_CODE_ACTION(15, "IEEE 1547-2018 PHI"),
    UTILITY_CODE_ACTION(17, "IEEE 1547-2018 NY ORU"),
    UTILITY_CODE_ACTION(19, "IEEE 1547-2018 RPU"),
    UTILITY_CODE_ACTION(20, "IEEE 1547-2018 Ameren"),
    UTILITY_CODE_ACTION(21, "IEEE 1547-2018 Sawnee EMC"),
#endif
#ifdef USE_DELTA_BDI_DANGER_DISABLE_EMS
    {"Disable EMS",
     "DISABLE EMS",
     {{StepKind::MODBUS, REG_EMS_SET, 0, 0, 0}, {StepKind::MODBUS, REG_SAVE_SYSTEM, 0, 0, 1}},
     2,
     REG_EMS_ENABLE,
     0},
#endif
};
const size_t DANGER_ACTIONS_COUNT = sizeof(DANGER_ACTIONS) / sizeof(DANGER_ACTIONS[0]);

const DangerAction *find_danger_action(const char *label) {
  for (const auto &a : DANGER_ACTIONS) {
    if (std::strcmp(a.label, label) == 0)
      return &a;
  }
  return nullptr;
}

Refusal check_danger(const DangerGate &gate) {
  if (!gate.verified)
    return Refusal::UNVERIFIED;
  if (!gate.fresh)
    return Refusal::STALE;
  if (!gate.grid_connected)
    return Refusal::GRID_NOT_CONNECTED;
  if (gate.busy)
    return Refusal::BUSY;
  return Refusal::NONE;
}

#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
// Raw values count 0.01 s.
const TripTimeLimit TRIP_TIME_LIMITS[TRIP_TIME_LIMITS_COUNT] = {
    {41617, "OV1", 100, 1300},   // 110-120 %: 1-13 s
    {41225, "UV1", 200, 2100},   // 60-88 %: 2-21 s
    {41221, "UV2", 100, 1100},   // 45-60 %: 1-11 s
    {44017, "OF1", 200, 30000},  // 60.5 Hz: 2-300 s
    {43617, "UF1", 200, 30000},  // 59.5 Hz: 2-300 s
    {44013, "OF2", 16, 1000},    // 62.0 Hz: 0.16-10 s
    {43613, "UF2", 16, 1000},    // 57.0 Hz: 0.16-10 s
};

int find_trip_time(uint16_t addr) {
  for (size_t i = 0; i < TRIP_TIME_LIMITS_COUNT; i++) {
    if (TRIP_TIME_LIMITS[i].addr == addr)
      return int(i);
  }
  return -1;
}

bool encode_trip_time(const TripTimeLimit &limit, float seconds, uint16_t *raw) {
  if (!(seconds >= 0.0f) || !(seconds <= 655.0f))
    return false;
  long r = std::lround(seconds * 100.0f);
  if (r < limit.min_raw || r > limit.max_raw)
    return false;
  *raw = uint16_t(r);
  return true;
}

bool make_trip_time_action(const TripTimeLimit &limit, uint16_t raw, TripTimeAction *out) {
  if (raw < limit.min_raw || raw > limit.max_raw)
    return false;
  std::snprintf(out->label, sizeof(out->label), "Set %s time to %u.%02u s", limit.name, raw / 100u, raw % 100u);
  std::snprintf(out->phrase, sizeof(out->phrase), "%s TIME %u.%02u", limit.name, raw / 100u, raw % 100u);
  out->action = DangerAction{out->label, out->phrase, {{StepKind::MODBUS, limit.addr, 0, 0, raw}}, 1, limit.addr, raw};
  return true;
}

static bool is_trip_time_action(const DangerAction &action) {
  if (action.step_count != 1 || action.steps[0].kind != StepKind::MODBUS)
    return false;
  const DangerStep &st = action.steps[0];
  int i = find_trip_time(st.addr);
  return i >= 0 && st.value >= TRIP_TIME_LIMITS[i].min_raw && st.value <= TRIP_TIME_LIMITS[i].max_raw &&
         action.check_addr == st.addr && action.check_value == st.value;
}
#endif

static bool is_danger_action(const DangerAction &action) {
  for (const auto &a : DANGER_ACTIONS) {
    if (&a == &action)
      return true;
  }
#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
  if (is_trip_time_action(action))
    return true;
#endif
  return false;
}

Frame danger_step_frame(const DangerAction &action, size_t step) {
  Frame f;
  if (!is_danger_action(action) || step >= action.step_count)
    return f;
  const DangerStep &st = action.steps[step];
  if (st.kind == StepKind::MODBUS) {
    push(f, MODBUS_ADDR);
    push(f, FN_WRITE_SINGLE);
    push(f, st.addr >> 8);
    push(f, st.addr & 0xFF);
    push(f, st.value >> 8);
    push(f, st.value & 0xFF);
    push_modbus_crc(f);
  } else {
    push(f, STX);
    push(f, ENQ);
    push(f, FRAMED_ADDR);
    push(f, 0x03);
    push(f, st.cmd);
    push(f, st.sub | FRAMED_WRITE_FLAG);
    push(f, st.value & 0xFF);
    uint16_t crc = crc16_framed(f.data + 1, f.len - 1);
    push(f, crc & 0xFF);
    push(f, crc >> 8);
    push(f, ETX);
  }
  return f;
}

bool step_acknowledged(const DangerStep &step, const Reply &reply) {
  if (step.kind == StepKind::MODBUS)
    return reply.kind == ReplyKind::WRITE_ACK && reply.addr == step.addr && reply.value == step.value;
  return reply.kind == ReplyKind::FRAMED && reply.fn == step.cmd && (reply.sub & 0x7F) == step.sub;
}

bool step_rejected(const DangerStep &step, const Reply &reply) {
  if (step.kind == StepKind::MODBUS)
    return reply.kind == ReplyKind::EXCEPTION;
  return reply.kind == ReplyKind::FRAMED_NAK && reply.fn == step.cmd && (reply.sub & 0x7F) == step.sub;
}

void DangerChallenge::issue(const DangerAction *action, uint16_t code, uint32_t now) {
  this->action_ = action;
  this->code_ = code;
  this->since_ = now;
}

size_t DangerChallenge::expected(char *out, size_t out_len) const {
  if (out_len == 0)
    return 0;
  if (this->action_ == nullptr) {
    out[0] = '\0';
    return 0;
  }
  int n = std::snprintf(out, out_len, "%s %04u", this->action_->phrase, this->code_);
  return n < 0 ? 0 : (size_t(n) < out_len ? size_t(n) : out_len - 1);
}

// One try per code: any answer, right or wrong, uses it up. Spaces around the answer are ignored; case is not.
ChallengeResult DangerChallenge::confirm(const char *typed, uint32_t now, const DangerAction **confirmed) {
  *confirmed = nullptr;
  if (this->action_ == nullptr)
    return ChallengeResult::NO_CHALLENGE;
  bool in_time = this->active(now);
  char want[DANGER_PROMPT_LEN];
  this->expected(want, sizeof(want));
  const DangerAction *action = this->action_;
  this->clear();
  if (!in_time)
    return ChallengeResult::EXPIRED;
  while (*typed == ' ')
    typed++;
  size_t len = std::strlen(typed);
  while (len > 0 && typed[len - 1] == ' ')
    len--;
  if (len != std::strlen(want) || std::strncmp(typed, want, len) != 0)
    return ChallengeResult::MISMATCH;
  *confirmed = action;
  return ChallengeResult::OK;
}
#endif

}  // namespace esphome::delta_bdi
