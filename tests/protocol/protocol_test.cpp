#include "../../components/delta_bdi/protocol.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

using namespace esphome::delta_bdi;

static int failures = 0;

#define CHECK(cond) \
  do { \
    if (!(cond)) { \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++; \
    } \
  } while (0)

static bool frame_is(const Frame &f, std::initializer_list<uint8_t> bytes) {
  if (f.len != bytes.size())
    return false;
  size_t i = 0;
  for (uint8_t b : bytes) {
    if (f.data[i++] != b)
      return false;
  }
  return true;
}

static std::vector<uint8_t> modbus_reply(std::initializer_list<uint8_t> body) {
  std::vector<uint8_t> v(body);
  uint16_t crc = crc16_modbus(v.data(), v.size());
  v.push_back(crc & 0xFF);
  v.push_back(crc >> 8);
  return v;
}

static std::vector<uint8_t> framed_reply(uint8_t ack, uint8_t cmd, uint8_t sub, std::initializer_list<uint8_t> data) {
  std::vector<uint8_t> v = {0x02, ack, 0x01, uint8_t(data.size() + 2), cmd, sub};
  v.insert(v.end(), data);
  uint16_t crc = crc16_framed(v.data() + 1, v.size() - 1);
  v.push_back(crc & 0xFF);
  v.push_back(crc >> 8);
  v.push_back(0x03);
  return v;
}

static Reply feed_chunked(Reassembler &r, const std::vector<uint8_t> &bytes, size_t chunk) {
  Reply out;
  for (size_t i = 0; i < bytes.size(); i += chunk) {
    size_t n = bytes.size() - i < chunk ? bytes.size() - i : chunk;
    out = r.feed(bytes.data() + i, n);
  }
  return out;
}

static void test_known_frames() {
  CHECK(frame_is(framed_request(FRAMED_SERIAL.cmd, FRAMED_SERIAL.sub),
                 {0x02, 0x05, 0x01, 0x02, 0x00, 0x09, 0xAC, 0x3A, 0x03}));
  CHECK(frame_is(framed_request(FRAMED_KEEPALIVE.cmd, FRAMED_KEEPALIVE.sub),
                 {0x02, 0x05, 0x01, 0x02, 0x01, 0x01, 0xAC, 0x6C, 0x03}));
  CHECK(frame_is(handshake_frame(), {0x01, 0x66, 0xC7, 0x56, 0x00, 0x01, 0x15, 0x66}));
}

static void test_read_frames() {
  Frame f = read_frame(REG_GRID_POWER);
  CHECK(f.len == 8);
  CHECK(f.data[0] == 0x01 && f.data[1] == 0x65 && f.data[2] == 0xC3 && f.data[3] == 0x47 && f.data[5] == 1);
  CHECK(crc16_modbus(f.data, 8) == 0);
  CHECK(read_frame(REG_BATTERY_FAULTS).data[5] == 2);
}

static void test_allowlist_refuses() {
  CHECK(read_frame(50038).empty());
  CHECK(read_frame(0).empty());
#ifndef USE_DELTA_BDI_DANGER
  CHECK(read_frame(REG_ZERO_EXPORT).empty());
#endif
  CHECK(framed_request(0, 10).empty());
  CHECK(framed_request(99, 99).empty());
}

static void test_read_reply_chunked() {
  Reassembler r;
  auto bytes = modbus_reply({0x01, 0x65, 0xC3, 0x47, 0x00, 0x01, 0x02, 0x0C, 0x2F});
  Reply rep = feed_chunked(r, bytes, 3);
  CHECK(rep.kind == ReplyKind::READ);
  CHECK(rep.addr == REG_GRID_POWER);
  CHECK(rep.value == 3119);
  CHECK(r.pending() == 0);
}

static void test_read_reply_32bit() {
  Reassembler r;
  auto bytes = modbus_reply({0x01, 0x65, 0xB3, 0xE9, 0x00, 0x02, 0x04, 0x00, 0x01, 0x00, 0x09});
  Reply rep = feed_chunked(r, bytes, 20);
  CHECK(rep.kind == ReplyKind::READ);
  CHECK(rep.value == 0x00010009);
}

static void test_bad_crc_dropped() {
  Reassembler r;
  auto bytes = modbus_reply({0x01, 0x65, 0xC3, 0x47, 0x00, 0x01, 0x02, 0x0C, 0x2F});
  bytes.back() ^= 0xFF;
  Reply rep = feed_chunked(r, bytes, 20);
  CHECK(rep.kind == ReplyKind::NONE);
  CHECK(r.pending() == 0);
}

static void test_exception_and_ack() {
  Reassembler r;
  Reply rep = feed_chunked(r, modbus_reply({0x01, 0x86, 0x02}), 20);
  CHECK(rep.kind == ReplyKind::EXCEPTION && rep.fn == 0x86 && rep.value == 2);
  rep = feed_chunked(r, modbus_reply({0x01, 0x06, 0xB5, 0xD8, 0x00, 0x64}), 20);
  CHECK(rep.kind == ReplyKind::WRITE_ACK && rep.addr == 46552 && rep.value == 100);
}

static void test_framed_replies() {
  Reassembler r;
  Reply rep = feed_chunked(r, framed_reply(0x06, 120, 2, {0x00, 0x00, 0x00, 0x88}), 5);
  CHECK(rep.kind == ReplyKind::FRAMED && rep.fn == 120 && rep.sub == 2 && rep.value == 0x88);
  rep = feed_chunked(r, framed_reply(0x15, 121, 2, {}), 20);
  CHECK(rep.kind == ReplyKind::FRAMED_NAK && rep.fn == 121 && rep.sub == 2);
  rep = feed_chunked(r, framed_reply(0x06, 0, 9, {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J'}), 20);
  CHECK(rep.kind == ReplyKind::FRAMED && rep.data_len == 10 && std::memcmp(rep.data, "ABCDEFGHIJ", 10) == 0);
}

static void test_garbage_resyncs() {
  Reassembler r;
  uint8_t junk[] = {0xFF, 0x00};
  CHECK(r.feed(junk, 2).kind == ReplyKind::NONE);
  CHECK(r.pending() == 0);
  Reply rep = feed_chunked(r, modbus_reply({0x01, 0x65, 0xC3, 0x47, 0x00, 0x01, 0x02, 0x00, 0x05}), 20);
  CHECK(rep.kind == ReplyKind::READ && rep.value == 5);
}

static void test_overflow_resets() {
  Reassembler r;
  std::vector<uint8_t> big(MAX_REPLY + 1, 0x02);
  CHECK(r.feed(big.data(), big.size()).kind == ReplyKind::NONE);
  CHECK(r.pending() == 0);
}

static void test_fault_format() {
  char buf[256];
  format_fault_bits(FAULT_NAMES_POWER_STAGE, 0, buf, sizeof(buf));
  CHECK(std::strcmp(buf, "None") == 0);
  format_fault_bits(FAULT_NAMES_POWER_STAGE, 0x3, buf, sizeof(buf));
  CHECK(std::strcmp(buf, "PV Under Voltage, PV Over Voltage") == 0);
  format_fault_bits(FAULT_NAMES_POWER_STAGE, 1u << 20, buf, sizeof(buf));
  CHECK(std::strcmp(buf, "Unknown fault (bit 20)") == 0);
  format_fault_bits(FAULT_NAMES_POWER_STAGE, 0x40 | (1u << 31), buf, sizeof(buf));
  CHECK(std::strcmp(buf, "Islanding Detected, Unknown fault (bit 31)") == 0);
  format_fault_bits(nullptr, 0x5, buf, sizeof(buf));
  CHECK(std::strcmp(buf, "Unknown fault (bit 0), Unknown fault (bit 2)") == 0);
  CHECK(format_fault_bits(FAULT_NAMES_BATTERY, 0xFFFFFFFF, buf, sizeof(buf)) == 255);
  CHECK(std::strlen(buf) == 255);
  format_fault_bits(FAULT_NAMES_BATTERY, 0xFFFFFFFF, buf, 16);
  CHECK(std::strlen(buf) == 15);
}

static void test_names() {
  CHECK(std::strcmp(running_mode_name(6), "Backup") == 0);
  CHECK(running_mode_name(9) == nullptr);
  CHECK(utility_code_name(8) == nullptr);
  CHECK(std::strcmp(utility_code_name(2), "CA Rule 21") == 0);
  CHECK(battery_state_name(2) == nullptr);
}

static void test_grid_status() {
  const uint32_t up = WHB_GRID_PRESENT | WHB_GRID_RELAY_CLOSED;
  CHECK(grid_status(up, 3000, -1, 17) == GridStatus::CONNECTED);
  CHECK(grid_status(up, -40, -1, 17) == GridStatus::CONNECTED);
  CHECK(grid_status(up, -600, -1, 17) == GridStatus::EXPORTING);
  CHECK(grid_status(0, 0, 2500, 17) == GridStatus::ISLANDING);
  CHECK(grid_status(WHB_GRID_PRESENT, 0, 2500, 17) == GridStatus::ISLANDING);
  CHECK(grid_status(WHB_GRID_PRESENT, 0, -1, 17) == GridStatus::RECONNECTING);
  CHECK(grid_status(0, 0, -1, 17) == GridStatus::GRID_OFF);
  CHECK(grid_status(0, 0, -1, -1) == GridStatus::GRID_OFF);
  CHECK(grid_status(0, 0, 10, 3600) == GridStatus::STARTING_BACKUP);
  CHECK(grid_status(WHB_GRID_PRESENT, 0, 10, 3600) == GridStatus::RECONNECTING);
  CHECK(grid_status(0, 0, 2500, 3600) == GridStatus::ISLANDING);
  CHECK(grid_status(WHB_GRID_RELAY_CLOSED, 0, -1, 17) == GridStatus::UNKNOWN);
  CHECK(grid_status(up | 0x01, 0, -1, 17) == GridStatus::CONNECTED);
  CHECK(std::strcmp(grid_status_name(GridStatus::GRID_OFF), "Grid off") == 0);
}

static Reply feed_all(Reassembler &r, const std::vector<uint8_t> &v) { return r.feed(v.data(), v.size()); }

static void test_identity_allowlist() {
  CHECK(find_read(REG_D2D_VERSION) != nullptr && find_read(REG_D2D_VERSION)->count == 2);
  CHECK(find_read(REG_WHB_VERSION) != nullptr && find_read(REG_WHB_VERSION)->count == 2);
  CHECK(find_read(REG_GRID_TIED_ONLY) != nullptr && find_read(REG_GRID_TIED_ONLY)->count == 1);
  CHECK(find_read(REG_BUSBAR_CAPACITY) != nullptr && find_read(REG_BUSBAR_CAPACITY)->count == 1);
  CHECK(find_read(REG_BMS1_VERSION) != nullptr && find_read(REG_BMS1_VERSION)->count == 2);
  CHECK(find_read(REG_BMS2_VERSION) != nullptr && find_read(REG_BMS2_VERSION)->count == 2);
  CHECK(!framed_request(120, 5).empty());
  CHECK(!framed_request(121, 5).empty());
  CHECK(!framed_request(123, 5).empty());
  CHECK(framed_request(110, 3).empty());
  Frame sys = framed_request(120, 5);
  CHECK(sys.len == 9 && sys.data[4] == 120 && sys.data[5] == 5 && sys.data[8] == 0x03);
  CHECK(crc16_framed(sys.data + 1, 5) == uint16_t(sys.data[6] | (sys.data[7] << 8)));
}

static void test_identity_decoders() {
  char buf[VERSION_LEN];
  Reassembler r;
  Reply v = feed_all(r, framed_reply(0x06, 120, 5, {1, 2, 3, 0}));
  CHECK(v.kind == ReplyKind::FRAMED && v.fn == 120 && v.sub == 5);
  CHECK(format_framed_version(v.data, v.data_len, buf, sizeof(buf)) && std::strcmp(buf, "1.2.3") == 0);
  CHECK(format_framed_version(v.data, 2, buf, sizeof(buf)) == false);
  Reply nak = feed_all(r, framed_reply(0x15, 121, 5, {}));
  CHECK(nak.kind == ReplyKind::FRAMED_NAK && nak.fn == 121 && nak.sub == 5);

  Reply d2d = feed_all(r, modbus_reply({0x01, 0x65, 0xB3, 0x56, 0x00, 0x02, 0x04, 0x01, 0x00, 0x00, 0x02}));
  CHECK(d2d.kind == ReplyKind::READ && d2d.addr == REG_D2D_VERSION && d2d.value == 0x01000002);
  CHECK(format_d2d_version(d2d.value, buf, sizeof(buf)) && std::strcmp(buf, "2.1.0") == 0);
  CHECK(format_d2d_version(0xFFFFFFFF, buf, sizeof(buf)) && std::strcmp(buf, "N/A") == 0);
  CHECK(format_d2d_version(0x00FFFFFF, buf, sizeof(buf)) && std::strcmp(buf, "255.0.255") == 0);

  CHECK(format_whb_version(65545, buf, sizeof(buf)) && std::strcmp(buf, "0.1.0.9") == 0);
  CHECK(format_whb_version(0xFFFFFFFF, buf, sizeof(buf)) && std::strcmp(buf, "N/A") == 0);
  CHECK(format_whb_version(0, buf, sizeof(buf)) && std::strcmp(buf, "N/A") == 0);

  CHECK(!bms_present(0xFFFFFFFF));
  CHECK(!bms_present(0));
  CHECK(bms_present(0x01020304));

  char serial[SERIAL_LEN];
  Reply sn = feed_all(r, framed_reply(0x06, 0, 9, {'0', '1', '2', '3', '4', '5'}));
  CHECK(sn.kind == ReplyKind::FRAMED && sn.fn == 0 && sn.sub == 9);
  CHECK(format_serial(sn.data, sn.data_len, serial, sizeof(serial)) && std::strcmp(serial, "012345") == 0);
  const uint8_t bad[] = {'0', 0x01};
  CHECK(format_serial(bad, 2, serial, sizeof(serial)) == false);

  char model[MODEL_LEN];
  CHECK(model_from_name("E4_BDI_TEST SN:0000", model, sizeof(model)) && std::strcmp(model, "E4_BDI") == 0);
  CHECK(model_from_name("E6_BDI", model, sizeof(model)) && std::strcmp(model, "E6_BDI") == 0);
  CHECK(model_from_name("E8_BDI_X", model, sizeof(model)) && std::strcmp(model, "E8_BDI") == 0);
  CHECK(model_from_name("E10_BDI", model, sizeof(model)) && std::strcmp(model, "E10_BDI") == 0);
  CHECK(model_from_name("E5_BDI", model, sizeof(model)) == false);
  CHECK(model_from_name("FR:R20", model, sizeof(model)) == false);
  CHECK(model_from_name("", model, sizeof(model)) == false);

  CHECK(std::strcmp(grid_tie_name(GridTie::BACKUP_READY), "Backup Ready") == 0);
  CHECK(std::strcmp(grid_tie_name(GridTie::GRID_TIED_ONLY), "Grid-Tied Only") == 0);
}

static void test_fingerprint() {
  Identity id;
  char fp[FINGERPRINT_LEN];
  CHECK(format_fingerprint(id, fp, sizeof(fp)) == 0 && fp[0] == '\0');
  std::strcpy(id.model, "E4_BDI");
  std::strcpy(id.system, "1.2.3");
  std::strcpy(id.power, "1.0.4");
  std::strcpy(id.safety, "N/A");
  std::strcpy(id.d2d, "2.1.0");
  std::strcpy(id.whb, "0.1.0.9");
  CHECK(!id.complete());
  id.grid_tie = GridTie::BACKUP_READY;
  CHECK(id.complete());
  CHECK(format_fingerprint(id, fp, sizeof(fp)) > 0);
  CHECK(std::strcmp(fp, "E4_BDI sys 1.2.3 pwr 1.0.4 safety N/A d2d 2.1.0 whb 0.1.0.9 backup-ready") == 0);
  id.grid_tie = GridTie::GRID_TIED_ONLY;
  format_fingerprint(id, fp, sizeof(fp));
  CHECK(std::strstr(fp, "grid-tied-only") != nullptr);
  CHECK(!is_known_fingerprint(fp));
  CHECK(!is_known_fingerprint(""));
  CHECK(!is_known_fingerprint(nullptr));
  id.clear();
  CHECK(!id.complete() && id.model[0] == '\0');
}

static void test_battery_registers() {
  CHECK(is_battery_register(REG_BATTERY_SOC));
  CHECK(is_battery_register(REG_BATTERY_FAULTS));
  CHECK(!is_battery_register(REG_GRID_POWER));
  CHECK(!is_battery_register(REG_BMS1_VERSION));
}

#ifdef USE_DELTA_BDI_CAUTION
static bool crc_ok(const Frame &f) {
  return f.len > 2 && crc16_modbus(f.data, f.len - 2) == uint16_t(f.data[f.len - 2] | (f.data[f.len - 1] << 8));
}

static void test_write_frames() {
  Frame f = write_frame(REG_EXPORT_LIMIT, 500);
  CHECK(f.len == 8 && f.data[0] == 0x01 && f.data[1] == 0x06 && f.data[2] == 0xB5 && f.data[3] == 0xD8 &&
        f.data[4] == 0x01 && f.data[5] == 0xF4 && crc_ok(f));
  Frame m = write_frame(REG_OPERATING_MODE, 4);
  CHECK(m.len == 13 && m.data[1] == 0x10 && m.data[2] == 0xB6 && m.data[3] == 0x08 && m.data[5] == 0x02 &&
        m.data[6] == 0x04 && m.data[7] == 0 && m.data[8] == 0 && m.data[9] == 0 && m.data[10] == 4 && crc_ok(m));
  Frame t = write_frame(REG_SELF_CONSUMPTION_START, encode_time(16, 30));
  CHECK(t.len == 8 && t.data[4] == 16 && t.data[5] == 30 && crc_ok(t));
  CHECK(write_frame(REG_UTILITY_CODE, 1).empty());
  CHECK(write_frame(REG_D2D_VERSION, 1).empty());
  CHECK(write_frame(REG_GRID_POWER, 0).empty());
  Reassembler r;
  std::vector<uint8_t> echo(f.data, f.data + f.len);
  Reply ack = r.feed(echo.data(), echo.size());
  CHECK(ack.kind == ReplyKind::WRITE_ACK && ack.addr == REG_EXPORT_LIMIT && ack.value == 500);
}

static void test_write_ranges() {
  for (uint16_t reg :
       {REG_BACKUP_RESERVE, REG_PROTECTION_LIMIT, REG_EXPORT_LIMIT, REG_MAX_CHARGE_RATE, REG_MAX_DISCHARGE_RATE}) {
    CHECK(check_write_value(reg, -32768) == Refusal::NONE);
    CHECK(check_write_value(reg, 32767) == Refusal::NONE);
    CHECK(check_write_value(reg, -32769) == Refusal::OUT_OF_RANGE);
    CHECK(check_write_value(reg, 32768) == Refusal::OUT_OF_RANGE);
  }
  Frame neg = write_frame(REG_EXPORT_LIMIT, -500);
  CHECK(neg.len == 8 && neg.data[4] == 0xFE && neg.data[5] == 0x0C);
  CHECK(check_write_value(REG_SELF_CONSUMPTION_END, encode_time(23, 59)) == Refusal::NONE);
  CHECK(check_write_value(REG_SELF_CONSUMPTION_END, encode_time(24, 0)) == Refusal::OUT_OF_RANGE);
  CHECK(check_write_value(REG_SELF_CONSUMPTION_END, encode_time(9, 60)) == Refusal::OUT_OF_RANGE);
  CHECK(check_write_value(REG_OPERATING_MODE, 20) == Refusal::NONE);
  CHECK(check_write_value(REG_OPERATING_MODE, 24) == Refusal::OUT_OF_RANGE);
  CHECK(check_write_value(REG_OPERATING_MODE, 6) == Refusal::OUT_OF_RANGE);
  CHECK(check_write_value(REG_UTILITY_CODE, 0) == Refusal::NOT_ON_ALLOWLIST);
  uint8_t code = 0;
  CHECK(operating_mode_code("Solar Only Backup", &code) && code == 8);
  CHECK(!operating_mode_code("Other", &code));
  CHECK(operating_mode_name(88) == nullptr);
}

static void test_write_gate() {
  WriteGate g;
  CHECK(check_write(g, REG_EXPORT_LIMIT, 0) == Refusal::UNVERIFIED);
  g.verified = true;
  CHECK(check_write(g, REG_EXPORT_LIMIT, 0) == Refusal::STALE);
  g.fresh = true;
  CHECK(check_write(g, REG_EXPORT_LIMIT, 0) == Refusal::NOT_ARMED);
  g.armed = true;
  CHECK(check_write(g, REG_EXPORT_LIMIT, 0) == Refusal::GRID_NOT_CONNECTED);
  CHECK(check_write(g, REG_OPERATING_MODE, 8) == Refusal::GRID_NOT_CONNECTED);
  CHECK(check_write(g, REG_BACKUP_RESERVE, 30) == Refusal::GRID_NOT_CONNECTED);
  g.grid_connected = true;
  CHECK(check_write(g, REG_EXPORT_LIMIT, 0) == Refusal::NONE);
  CHECK(check_write(g, REG_EXPORT_LIMIT, 40000) == Refusal::OUT_OF_RANGE);
  g.busy = true;
  CHECK(check_write(g, REG_EXPORT_LIMIT, 0) == Refusal::BUSY);
  g.busy = false;
  CHECK(check_write(g, REG_BACKUP_RESERVE, 30) == Refusal::NONE);
  CHECK(check_write(g, REG_PROTECTION_LIMIT, 90) == Refusal::NONE);
  CHECK(std::strcmp(refusal_reason(Refusal::NOT_ARMED), "Acknowledge risk is not on") == 0);
}

static WriteGate open_gate() {
  WriteGate g;
  g.verified = g.fresh = g.armed = g.grid_connected = true;
  return g;
}

static void test_sleep_solar_ds() {
  uint16_t addr = 0;
  int32_t value = 0;
  sleep_register(false, true, &addr, &value);
  CHECK(addr == REG_SLEEP_SAVED && value == 0);
  sleep_register(false, false, &addr, &value);
  CHECK(addr == REG_SLEEP_SAVED && value == 1);
  sleep_register(true, true, &addr, &value);
  CHECK(addr == REG_SYSTEM_SLEEP && value == 1);

  WriteGate g = open_gate();
  CHECK(check_write(g, REG_SLEEP_SAVED, 0) == Refusal::EMS_UNKNOWN);
  g.ems_known = true;
  CHECK(check_write(g, REG_SYSTEM_SLEEP, 1) == Refusal::WRONG_SLEEP_REGISTER);
  CHECK(check_write(g, REG_SLEEP_SAVED, 0) == Refusal::NONE);
  CHECK(check_write(g, REG_SLEEP_SAVED, 1) == Refusal::NONE);
  CHECK(check_write(g, REG_SLEEP_SAVED, 2) == Refusal::OUT_OF_RANGE);
  CHECK(check_write(g, REG_SOLAR_ONLY, 1) == Refusal::NEEDS_EMS_ENABLED);
  g.ems_enabled = true;
  CHECK(check_write(g, REG_SLEEP_SAVED, 0) == Refusal::WRONG_SLEEP_REGISTER);
  CHECK(check_write(g, REG_SYSTEM_SLEEP, 1) == Refusal::NONE);
  CHECK(check_write(g, REG_SOLAR_ONLY, 1) == Refusal::NONE);
  CHECK(check_write(g, REG_SOLAR_ONLY, 0) == Refusal::NEEDS_GRID_TIED_ONLY);
  g.grid_tied_only = true;
  CHECK(check_write(g, REG_SOLAR_ONLY, 0) == Refusal::NONE);
  g.grid_connected = false;
  CHECK(check_write(g, REG_SYSTEM_SLEEP, 1) == Refusal::GRID_NOT_CONNECTED);
  CHECK(check_write(g, REG_SOLAR_ONLY, 1) == Refusal::GRID_NOT_CONNECTED);

  WriteGate d = open_gate();
  CHECK(check_write(d, REG_DS_SHUTDOWN, 1) == Refusal::DS_STATE_UNKNOWN);
  d.ds_known = true;
  d.ds_charge_state = 1;
  CHECK(check_write(d, REG_DS_SHUTDOWN, 1) == Refusal::DS_NOT_ISOLATED);
  d.ds_charge_state = 0;
  CHECK(check_write(d, REG_DS_SHUTDOWN, 1) == Refusal::NONE);
  d.armed = false;
  CHECK(check_write(d, REG_DS_SHUTDOWN, 1) == Refusal::NONE);
  d.grid_connected = false;
  CHECK(check_write(d, REG_DS_SHUTDOWN, 1) == Refusal::NONE);
  d.verified = false;
  CHECK(check_write(d, REG_DS_SHUTDOWN, 1) == Refusal::UNVERIFIED);
  CHECK(check_write(d, REG_DS_SHUTDOWN, 0) == Refusal::OUT_OF_RANGE);
  Frame f = write_frame(REG_DS_SHUTDOWN, 1);
  CHECK(f.len == 8 && f.data[2] == 0x9D && f.data[3] == 0xDC && f.data[5] == 0x01);
  CHECK(read_frame(REG_DS_SHUTDOWN).empty());
  CHECK(find_read(REG_DS_CHARGE_STATE) != nullptr && find_read(REG_EMS_ENABLE) != nullptr);
}

static void test_acknowledge() {
  Acknowledge a;
  CHECK(!a.armed(0));
  a.arm(1000);
  CHECK(a.armed(1000) && a.armed(60999));
  CHECK(a.seconds_left(1000) == 60 && a.seconds_left(1001) == 60 && a.seconds_left(60999) == 1);
  CHECK(a.seconds_left(61000) == 0);
  CHECK(!a.armed(61000));
  CHECK(!a.consume(61000));
  a.arm(5000);
  CHECK(a.consume(5001));
  CHECK(!a.armed(5002) && !a.consume(5002) && a.seconds_left(5002) == 0);
  a.arm(0xFFFFF000u);
  CHECK(a.armed(0x00000100u));
  a.disarm();
  CHECK(!a.armed(0x00000100u));
  CHECK(find_read(REG_OPERATING_MODE) != nullptr && find_read(REG_OPERATING_MODE)->count == 2);
  CHECK(find_read(REG_BACKUP_RESERVE) != nullptr);
}
#endif

#ifdef USE_DELTA_BDI_DANGER
static void test_danger_actions() {
#ifdef USE_DELTA_BDI_CAUTION
  CHECK(write_frame(REG_ZERO_EXPORT, 1).empty());
  CHECK(write_frame(REG_UTILITY_CODE, 1).empty());
  CHECK(write_frame(REG_EMS_SET, 0).empty());
#endif
  CHECK(find_read(REG_ZERO_EXPORT) != nullptr && find_read(REG_ZERO_EXPORT)->count == 1);
  CHECK(find_read(REG_EMS_ENABLE) != nullptr);
  CHECK(find_danger_action("None") == nullptr);

#ifdef USE_DELTA_BDI_DANGER_ZERO_EXPORT
  const DangerAction *on = find_danger_action("Enable zero export");
  const DangerAction *off = find_danger_action("Disable zero export");
  CHECK(on != nullptr && off != nullptr && on->step_count == 1 && on->check_addr == REG_ZERO_EXPORT &&
        on->check_value == 1 && off->check_value == 0);
  Frame f = danger_step_frame(*on, 0);
  CHECK(f.len == 8 && f.data[0] == 0x01 && f.data[1] == 0x06 && f.data[2] == 0x9E && f.data[3] == 0x1E &&
        f.data[4] == 0x00 && f.data[5] == 0x01 && crc16_modbus(f.data, 6) == uint16_t(f.data[6] | (f.data[7] << 8)));
  CHECK(danger_step_frame(*on, 1).empty());
  DangerAction forged = *on;
  CHECK(danger_step_frame(forged, 0).empty());
#else
  CHECK(find_danger_action("Enable zero export") == nullptr);
#endif

#ifdef USE_DELTA_BDI_DANGER_UTILITY_CODE
  const DangerAction *uc = find_danger_action("Set utility code: IEEE 1547-2018");
  CHECK(uc != nullptr && std::strcmp(uc->phrase, "UTILITY CODE 10") == 0 && uc->step_count == 2 &&
        uc->check_addr == REG_UTILITY_CODE && uc->check_value == 10);
  Frame w = danger_step_frame(*uc, 0);
  CHECK(w.len == 8 && w.data[1] == 0x06 && w.data[2] == 0xC3 && w.data[3] == 0x70 && w.data[5] == 10);
  Frame save = danger_step_frame(*uc, 1);
  CHECK(save.len == 10 && save.data[0] == 0x02 && save.data[1] == 0x05 && save.data[2] == 0x01 &&
        save.data[3] == 0x03 && save.data[4] == 120 && save.data[5] == 0x89 && save.data[6] == 207 &&
        save.data[9] == 0x03 && crc16_framed(save.data + 1, 6) == uint16_t(save.data[7] | (save.data[8] << 8)));
  CHECK(find_danger_action("Set utility code: IEEE 1547a") != nullptr);
  CHECK(find_danger_action("Set utility code: Kauai")->check_value == 9);
  size_t codes = 0;
  for (size_t i = 0; i < DANGER_ACTIONS_COUNT; i++) {
    if (DANGER_ACTIONS[i].check_addr == REG_UTILITY_CODE) {
      codes++;
      CHECK(utility_code_name(DANGER_ACTIONS[i].check_value) != nullptr);
    }
  }
  CHECK(codes == 19);

  Reassembler r;
  Reply ack = r.feed(w.data, w.len);
  CHECK(step_acknowledged(uc->steps[0], ack) && !step_rejected(uc->steps[0], ack));
  std::vector<uint8_t> save_ack = framed_reply(0x06, 120, 0x89, {207});
  Reply sa = r.feed(save_ack.data(), save_ack.size());
  CHECK(step_acknowledged(uc->steps[1], sa));
  std::vector<uint8_t> save_nak = framed_reply(0x15, 120, 0x89, {});
  Reply sn = r.feed(save_nak.data(), save_nak.size());
  CHECK(!step_acknowledged(uc->steps[1], sn) && step_rejected(uc->steps[1], sn));
  CHECK(!step_acknowledged(uc->steps[0], sa));
#else
  CHECK(find_danger_action("Set utility code: IEEE 1547a") == nullptr);
#endif

#ifdef USE_DELTA_BDI_DANGER_DISABLE_EMS
  const DangerAction *ems = find_danger_action("Disable EMS");
  CHECK(ems != nullptr && ems->step_count == 2 && ems->steps[0].addr == REG_EMS_SET && ems->steps[0].value == 0 &&
        ems->steps[1].addr == REG_SAVE_SYSTEM && ems->steps[1].value == 1 && ems->check_addr == REG_EMS_ENABLE &&
        ems->check_value == 0);
#else
  CHECK(find_danger_action("Disable EMS") == nullptr);
#endif
  for (size_t i = 0; i < DANGER_ACTIONS_COUNT; i++) {
    for (size_t k = 0; k < DANGER_ACTIONS[i].step_count; k++) {
      const DangerStep &st = DANGER_ACTIONS[i].steps[k];
      CHECK(!(st.kind == StepKind::MODBUS && st.addr == REG_EMS_SET && st.value != 0));
    }
  }
}

static void test_danger_gate() {
  DangerGate g;
  CHECK(check_danger(g) == Refusal::UNVERIFIED);
  g.verified = true;
  CHECK(check_danger(g) == Refusal::STALE);
  g.fresh = true;
  CHECK(check_danger(g) == Refusal::GRID_NOT_CONNECTED);
  g.grid_connected = true;
  CHECK(check_danger(g) == Refusal::NONE);
  g.busy = true;
  CHECK(check_danger(g) == Refusal::BUSY);
  CHECK(std::strcmp(refusal_reason(Refusal::GRID_NOT_CONNECTED), "grid status is not Connected") == 0);
}

static void test_danger_challenge() {
  if (DANGER_ACTIONS_COUNT == 0)
    return;
  const DangerAction *on = &DANGER_ACTIONS[0];
  auto typed = [on](const char *pad, const char *code, const char *tail = "") {
    static char buf[DANGER_PROMPT_LEN + 4];
    std::snprintf(buf, sizeof(buf), "%s%s %s%s", pad, on->phrase, code, tail);
    return buf;
  };
  const DangerAction *got = nullptr;
  DangerChallenge c;
  CHECK(c.confirm(typed("", "0482"), 0, &got) == ChallengeResult::NO_CHALLENGE && got == nullptr);
  c.issue(on, 482, 1000);
  char want[DANGER_PROMPT_LEN];
  c.expected(want, sizeof(want));
  CHECK(std::strcmp(want, typed("", "0482")) == 0);
  CHECK(c.active(60999) && !c.active(61000));
  CHECK(c.seconds_left(1000) == 60 && c.seconds_left(60999) == 1 && c.seconds_left(61000) == 0);
  CHECK(c.confirm(typed("  ", "0482", " "), 2000, &got) == ChallengeResult::OK && got == on);
  CHECK(!c.pending());
  CHECK(c.confirm(typed("", "0482"), 2001, &got) == ChallengeResult::NO_CHALLENGE);
  c.issue(on, 482, 1000);
  CHECK(c.confirm(typed("", "0483"), 2000, &got) == ChallengeResult::MISMATCH && got == nullptr);
  CHECK(c.confirm(typed("", "0482"), 2001, &got) == ChallengeResult::NO_CHALLENGE);
  c.issue(on, 482, 1000);
  char lower[DANGER_PROMPT_LEN + 4];
  std::snprintf(lower, sizeof(lower), "%s", typed("", "0482"));
  for (char *p = lower; *p; p++)
    *p = static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
  CHECK(c.confirm(lower, 2000, &got) == ChallengeResult::MISMATCH);
  c.issue(on, 482, 1000);
  CHECK(c.confirm(typed("", "0482"), 61000, &got) == ChallengeResult::EXPIRED && got == nullptr);
  c.issue(on, 7, 0xFFFFF000u);
  CHECK(c.confirm(typed("", "0007"), 0x00000100u, &got) == ChallengeResult::OK);
}
#endif

#ifdef USE_DELTA_BDI_GRID_CODE
static bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

static void test_grid_code() {
  const GridCodeSetting &ov2_time = GRID_CODE_SETTINGS[find_grid_code_setting(41613)];
  CHECK(near(decode_grid_code(ov2_time, 16), 0.16f));
  const GridCodeSetting &ov2 = GRID_CODE_SETTINGS[find_grid_code_setting(41616)];
  CHECK(near(decode_grid_code(ov2, 120), 120.0f));
  const GridCodeSetting &of2 = GRID_CODE_SETTINGS[find_grid_code_setting(44014)];
  CHECK(near(decode_grid_code(of2, 6200), 62.0f));
  const GridCodeSetting &uf1_time = GRID_CODE_SETTINGS[find_grid_code_setting(43617)];
  CHECK(near(decode_grid_code(uf1_time, 30000), 300.0f));
  CHECK(near(decode_grid_code(uf1_time, 60000), 600.0f));
  CHECK(near(decode_grid_code(uf1_time, 60001), 600.1f));
  CHECK(near(decode_grid_code(uf1_time, 65535), 1153.5f));
  const GridCodeSetting &fw_start = GRID_CODE_SETTINGS[find_grid_code_setting(41091)];
  CHECK(near(decode_grid_code(fw_start, 36), 60.36f));
  CHECK(near(decode_grid_code(fw_start, 0xFFDC), 59.64f));
  const GridCodeSetting &pf = GRID_CODE_SETTINGS[find_grid_code_setting(40616)];
  CHECK(near(decode_grid_code(pf, 1000), 1.0f));
  CHECK(near(decode_grid_code(pf, uint16_t(-900)), -0.9f));
  const GridCodeSetting &q1 = GRID_CODE_SETTINGS[find_grid_code_setting(40715)];
  CHECK(near(decode_grid_code(q1, uint16_t(-440)), -44.0f));

  for (size_t i = 0; i < GRID_CODE_SETTINGS_COUNT; i++) {
    uint16_t addr = GRID_CODE_SETTINGS[i].read.addr;
    CHECK(find_grid_code_setting(addr) == int(i));
    CHECK(!read_frame(addr).empty());
    CHECK(GRID_CODE_SETTINGS[i].divisor != 0);
  }
  Frame fn = read_frame(REG_GRID_FUNCTIONS);
  CHECK(!fn.empty() && fn.data[5] == 2);
  CHECK(!read_frame(REG_POWER_PRIORITY).empty());
  CHECK(is_framed_read(FRAMED_GRID_VOLTAGE.cmd, FRAMED_GRID_VOLTAGE.sub));

  uint8_t v208[] = {15};
  uint8_t v240[] = {17};
  uint8_t odd[] = {3};
  CHECK(near(decode_grid_voltage(v208, 1), 208.0f));
  CHECK(near(decode_grid_voltage(v240, 1), 240.0f));
  CHECK(std::isnan(decode_grid_voltage(odd, 1)));
  CHECK(std::isnan(decode_grid_voltage(v208, 0)));
}
#else
static void test_grid_code() {
  CHECK(read_frame(41613).empty());
  CHECK(read_frame(49908).empty());
  CHECK(!is_framed_read(80, 10));
}
#endif

#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
static void test_trip_times() {
  for (const auto &t : TRIP_TIME_LIMITS) {
    int g = find_grid_code_setting(t.addr);
    CHECK(g >= 0 && t.min_raw < t.max_raw);
    CHECK(std::fabs(decode_grid_code(GRID_CODE_SETTINGS[g], t.max_raw) - t.max_raw / 100.0f) < 0.001f);
  }
  CHECK(find_trip_time(41613) < 0 && find_trip_time(41217) < 0 && find_trip_time(41618) < 0);
  const TripTimeLimit &ov1 = TRIP_TIME_LIMITS[find_trip_time(41617)];
  const TripTimeLimit &of2 = TRIP_TIME_LIMITS[find_trip_time(44013)];
  uint16_t raw = 0;
  CHECK(encode_trip_time(ov1, 5.0f, &raw) && raw == 500);
  CHECK(encode_trip_time(ov1, 1.0f, &raw) && raw == 100);
  CHECK(encode_trip_time(ov1, 13.0f, &raw) && raw == 1300);
  raw = 7;
  CHECK(!encode_trip_time(ov1, 0.99f, &raw) && !encode_trip_time(ov1, 13.01f, &raw) && raw == 7);
  CHECK(!encode_trip_time(ov1, -1.0f, &raw) && !encode_trip_time(ov1, NAN, &raw) && !encode_trip_time(ov1, 1e9f, &raw));
  CHECK(encode_trip_time(of2, 0.16f, &raw) && raw == 16 && !encode_trip_time(of2, 0.15f, &raw));
  const TripTimeLimit &uf1 = TRIP_TIME_LIMITS[find_trip_time(43617)];
  CHECK(encode_trip_time(uf1, 300.0f, &raw) && raw == 30000 && !encode_trip_time(uf1, 300.01f, &raw));

  TripTimeAction a;
  CHECK(!make_trip_time_action(ov1, 99, &a) && !make_trip_time_action(ov1, 1301, &a));
  CHECK(make_trip_time_action(ov1, 500, &a));
  CHECK(std::strcmp(a.label, "Set OV1 time to 5.00 s") == 0 && std::strcmp(a.phrase, "OV1 TIME 5.00") == 0);
  CHECK(a.action.label == a.label && a.action.phrase == a.phrase && a.action.step_count == 1 &&
        a.action.check_addr == 41617 && a.action.check_value == 500);
  Frame f = danger_step_frame(a.action, 0);
  CHECK(f.len == 8 && f.data[0] == 0x01 && f.data[1] == 0x06 && f.data[2] == 0xA2 && f.data[3] == 0x91 &&
        f.data[4] == 0x01 && f.data[5] == 0xF4 && crc16_modbus(f.data, 6) == uint16_t(f.data[6] | (f.data[7] << 8)));
  CHECK(danger_step_frame(a.action, 1).empty());

  DangerAction forged = a.action;
  forged.steps[0].value = 1301;
  forged.check_value = 1301;
  CHECK(danger_step_frame(forged, 0).empty());
  forged = a.action;
  forged.steps[0].addr = 41613;
  forged.check_addr = 41613;
  CHECK(danger_step_frame(forged, 0).empty());
  forged = a.action;
  forged.check_value = 600;
  CHECK(danger_step_frame(forged, 0).empty());
  forged = a.action;
  forged.steps[0].kind = StepKind::FRAMED;
  CHECK(danger_step_frame(forged, 0).empty());

  DangerChallenge c;
  c.issue(&a.action, 482, 1000);
  char want[DANGER_PROMPT_LEN];
  c.expected(want, sizeof(want));
  CHECK(std::strcmp(want, "OV1 TIME 5.00 0482") == 0);
  const DangerAction *got = nullptr;
  CHECK(c.confirm("OV1 TIME 5.00 0482", 2000, &got) == ChallengeResult::OK && got == &a.action);
  CHECK(std::strcmp(refusal_reason(Refusal::WRONG_UTILITY_CODE), "utility code is not IEEE 1547a") == 0);
  CHECK(find_read(41617) != nullptr && find_read(43613) != nullptr);
}
#endif

int main() {
  test_grid_code();
#ifdef USE_DELTA_BDI_DANGER_TRIP_TIMES
  test_trip_times();
#endif
#ifdef USE_DELTA_BDI_DANGER
  test_danger_actions();
  test_danger_gate();
  test_danger_challenge();
#endif
#ifdef USE_DELTA_BDI_CAUTION
  test_write_frames();
  test_write_ranges();
  test_write_gate();
  test_acknowledge();
  test_sleep_solar_ds();
#endif
  test_identity_allowlist();
  test_identity_decoders();
  test_fingerprint();
  test_battery_registers();
  test_known_frames();
  test_read_frames();
  test_allowlist_refuses();
  test_read_reply_chunked();
  test_read_reply_32bit();
  test_bad_crc_dropped();
  test_exception_and_ack();
  test_framed_replies();
  test_garbage_resyncs();
  test_overflow_resets();
  test_fault_format();
  test_names();
  test_grid_status();
  CHECK(!read_frame(REG_DARK_START_VOLTAGE).empty());
  CHECK(!read_frame(REG_GRID_PRESENCE).empty());
  CHECK(find_read(REG_UNIDENTIFIED_40390) != nullptr && find_read(REG_UNIDENTIFIED_40390)->count == 2);
  CHECK(find_read(REG_UNIDENTIFIED_40392) != nullptr && find_read(REG_UNIDENTIFIED_40392)->count == 2);
  CHECK(find_read(REG_UNIDENTIFIED_40396) != nullptr && find_read(REG_UNIDENTIFIED_40396)->count == 1);
  if (failures == 0)
    std::printf("protocol: all tests passed\n");
  return failures == 0 ? 0 : 1;
}
