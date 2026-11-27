#include "../../components/delta_bdi/protocol.h"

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
  CHECK(read_frame(50033).empty());
  CHECK(read_frame(0).empty());
  CHECK(read_frame(40478).empty());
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

int main() {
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
