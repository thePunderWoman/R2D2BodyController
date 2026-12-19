// Native tests for CAPI on the body: the servo calibration table, the SERVO
// and CMD capabilities (through the CapabilitiesAPI Board and its parser), the
// link's path rules and pacing, and the CommandRunner's handling of CAPI and
// mesh lines.
#include <unity.h>

#include <string.h>

#include <string>
#include <utility>
#include <vector>

#include "logic/body_pose.h"
#include "logic/capi_commands.h"
#include "logic/capi_link.h"
#include "logic/capi_servos.h"
#include "logic/capi_wifiap.h"
#include "logic/command_runner.h"
#include "logic/servo_settings.h"

using capabilities::Board;
using capabilities::BoardDescription;
using capabilities::ServoState;

// ── Helpers ──────────────────────────────────────────────────────────────────

// A reply line without its "*HH" checksum.
static std::string body(const std::string& line) {
  const size_t star = line.rfind('*');
  return star == std::string::npos ? line : line.substr(0, star);
}

static std::string joined(const std::vector<std::string>& lines) {
  std::string all;
  for (const auto& s : lines) all += s + "\n";
  return all;
}

static ServoSettings settings(uint16_t closedUs, uint16_t openUs, uint16_t speedMs,
                              const char* label, const char* group) {
  ServoSettings s = {};
  s.closedUs = closedUs;
  s.openUs = openUs;
  s.speedMs = speedMs;
  strncpy(s.label, label, sizeof(s.label) - 1);
  strncpy(s.group, group, sizeof(s.group) - 1);
  return s;
}

// Two servos like the body's: a CBI-style door with lights on channel 2, and
// an arm (no lights, open below closed) on channel 5.
static const ServoSettings kDefaults[2] = {
  settings(1780, 1100, 226, "CBI door", "Body/Doors"),
  settings(1780, 650, 452, "Top utility arm", "Body/Arms"),
};

static const BodyServoSpec kSpecs[2] = {
  {"M2", 1u << 5, {2, &DoorFlags::cbi, "CBION", "CBIOFF", 120, 100}},
  {"M5", 1u << 1, {5, &DoorFlags::topArm, nullptr, nullptr, 100, 100}},
};

class FakeOutputs : public BodyOutputs {
 public:
  std::vector<std::string> calls;
  void moveServo(uint8_t ch, uint16_t pos, uint16_t speed) override {
    calls.push_back("servo " + std::to_string(ch) + " " + std::to_string(pos) + " " +
                    std::to_string(speed));
  }
  void panelLight(const char* cmd) override { calls.push_back(std::string("light ") + cmd); }
  void busCommand(const char* cmd) override { calls.push_back(std::string("bus ") + cmd); }
  void stopSound() override { calls.push_back("sound off"); }
  void statusLed(bool on) override { calls.push_back(on ? "led on" : "led off"); }
};

class FakeServoIO : public BodyServoIO {
 public:
  std::vector<std::string> calls;
  std::vector<uint8_t> stored;
  bool storeOk = true;
  ServoState state(uint8_t channel) override {
    return channel == 2 ? ServoState::kHeld : ServoState::kIdle;
  }
  void relax(uint8_t channel) override { calls.push_back("relax " + std::to_string(channel)); }
  void closeAll() override { calls.push_back("close all"); }
  bool store(const uint8_t* blob, size_t size) override {
    calls.push_back("store");
    stored.assign(blob, blob + size);
    return storeOk;
  }
  void takeControl() override { calls.push_back("take control"); }
  bool latched = false;
  bool stopped() override { return latched; }
};

class FakeWifiApIO : public BodyWifiApIO {
 public:
  bool enabled = false;
  bool enableOk = true;
  std::string ip = "192.168.4.1";
  std::vector<std::string> calls;

  bool isEnabled() const override { return enabled; }
  bool readIp(char* out, size_t size) const override {
    if (ip.empty() || ip.size() >= size) return false;
    strcpy(out, ip.c_str());
    return true;
  }
  bool setEnabled(bool on) override {
    calls.push_back(on ? "ap on" : "ap off");
    if (!enableOk) return false;
    enabled = on;
    return true;
  }
};

static size_t fakeCount() { return 2; }
static const char* fakeName(size_t i) { return i == 0 ? "LDOOR" : "CANTINA"; }
static const char* fakeDescription(size_t i) { return i == 0 ? "Toggle the left door" : ""; }

static const BoardDescription kDescription = {
  "BODY", "Body Controller", "ESP32-C3", "2.0.0+gabc1234", "2026-12-16",
  "Test body", capabilities::kOtaFlag, "BD:",
};

// A Board answering for the two servos, fake command table and WIFIAP v2.
struct Body {
  ServoTable table{kDefaults, 2};
  FakeOutputs out;
  DoorFlags flags;
  FakeServoIO io;
  FakeWifiApIO wifiApIo;
  BodyServos servos{table, kSpecs, out, flags, io};
  BodyCommands commands{fakeCount, fakeName, fakeDescription};
  BodyWifiAp wifiAp{"BodyController", wifiApIo};
  Board board{kDescription, &servos, &commands, 100};

  Body() { board.setWifiApHandler(&wifiAp); }

  // Every line of the reply to one request.
  std::vector<std::string> ask(const char* line) {
    std::vector<std::string> lines;
    char out[capabilities::kReplyBufferSize];
    for (uint8_t i = 0;; i++) {
      capabilities::Answer a = board.answer(line, strlen(line), i, out, sizeof(out));
      if (a.length != 0) lines.push_back(body(std::string(out, a.length)));
      if (!a.more) break;
    }
    return lines;
  }
};

// ── Servo table ──────────────────────────────────────────────────────────────

void test_percent_to_pulse_either_way_round() {
  TEST_ASSERT_EQUAL_UINT16(1780, percentToPulse(0, 1780, 1100));
  TEST_ASSERT_EQUAL_UINT16(1440, percentToPulse(50, 1780, 1100));
  TEST_ASSERT_EQUAL_UINT16(1100, percentToPulse(100, 1780, 1100));
  TEST_ASSERT_EQUAL_UINT16(1250, percentToPulse(25, 1000, 2000));
  TEST_ASSERT_EQUAL_UINT16(2000, percentToPulse(150, 1000, 2000));
}

void test_maestro_speed_for_travel_time() {
  // 700 us in 233 ms: 700 * 40 / 233 = 120.17, rounded up so it's never slower.
  TEST_ASSERT_EQUAL_UINT16(121, maestroSpeedFor(1500, 2200, 233));
  TEST_ASSERT_EQUAL_UINT16(0, maestroSpeedFor(1500, 2200, 0));  // as fast as possible
  TEST_ASSERT_EQUAL_UINT16(0, maestroSpeedFor(1500, 1500, 500));
  TEST_ASSERT_EQUAL_UINT16(kMaxMaestroSpeed, maestroSpeedFor(400, 2600, 1));
  TEST_ASSERT_EQUAL_UINT16(1, maestroSpeedFor(1500, 1501, 60000));
}

void test_travel_ms_is_the_inverse() {
  TEST_ASSERT_EQUAL_UINT16(233, travelMsFor(1500, 2200, 120));
  TEST_ASSERT_EQUAL_UINT16(0, travelMsFor(1500, 2200, 0));
  // The body's defaults come back to (about) the BD: speed.
  const uint16_t ms = travelMsFor(1780, 1100, 120);
  TEST_ASSERT_UINT16_WITHIN(1, 120, maestroSpeedFor(1780, 1100, ms));
}

void test_clamp_holds_moves_inside_the_ends() {
  ServoTable table(kDefaults, 2);
  TEST_ASSERT_EQUAL_UINT16(1100, table.clamp(0, 900));
  TEST_ASSERT_EQUAL_UINT16(1780, table.clamp(0, 2000));
  TEST_ASSERT_EQUAL_UINT16(1500, table.clamp(0, 1500));
  TEST_ASSERT_EQUAL_UINT16(650, table.clamp(1, 600));
}

void test_reset_restores_defaults() {
  ServoTable table(kDefaults, 2);
  table.live(0).openUs = 1200;
  table.live(1).openUs = 700;
  table.reset(0);
  TEST_ASSERT_EQUAL_UINT16(1100, table.openUs(0));
  TEST_ASSERT_EQUAL_UINT16(700, table.openUs(1));
  table.live(0).openUs = 1200;
  table.reset(ServoTable::kAll);
  TEST_ASSERT_EQUAL_UINT16(1100, table.openUs(0));
  TEST_ASSERT_EQUAL_UINT16(650, table.openUs(1));
}

void test_save_and_load_round_trip() {
  ServoTable table(kDefaults, 2);
  table.live(0).openUs = 1150;
  table.live(1).hasAccel = true;
  table.live(1).accel = 40;
  strcpy(table.live(1).label, "Gripper");
  uint8_t blob[ServoTable::kMaxBlobSize];
  const size_t size = table.save(blob, sizeof(blob));
  TEST_ASSERT_EQUAL_UINT32(ServoTable::kBlobHeader + 2 * ServoTable::kBlobPerServo, size);

  ServoTable fresh(kDefaults, 2);
  TEST_ASSERT_TRUE(fresh.load(blob, size));
  TEST_ASSERT_EQUAL_UINT16(1150, fresh.openUs(0));
  TEST_ASSERT_TRUE(fresh[1].hasAccel);
  TEST_ASSERT_EQUAL_UINT8(40, fresh[1].accel);
  TEST_ASSERT_EQUAL_STRING("Gripper", fresh[1].label);
  TEST_ASSERT_EQUAL_STRING("Body/Arms", fresh[1].group);
}

void test_save_needs_room() {
  ServoTable table(kDefaults, 2);
  uint8_t blob[10];
  TEST_ASSERT_EQUAL_UINT32(0, table.save(blob, sizeof(blob)));
}

void test_load_rejects_a_blob_it_cant_trust() {
  ServoTable table(kDefaults, 2);
  uint8_t good[ServoTable::kMaxBlobSize];
  const size_t size = table.save(good, sizeof(good));
  uint8_t blob[ServoTable::kMaxBlobSize];

  memcpy(blob, good, size);
  blob[0] = 'X';  // magic
  TEST_ASSERT_FALSE(table.load(blob, size));

  memcpy(blob, good, size);
  blob[3] = 3;  // servo count
  TEST_ASSERT_FALSE(table.load(blob, size));

  TEST_ASSERT_FALSE(table.load(good, size - 1));  // size

  memcpy(blob, good, size);
  blob[ServoTable::kBlobHeader] = 0;  // closed_us of servo 0 = 0 (below kMinEndUs)
  blob[ServoTable::kBlobHeader + 1] = 0;
  TEST_ASSERT_FALSE(table.load(blob, size));

  memcpy(blob, good, size);
  memset(blob + ServoTable::kBlobHeader + 8, 'A', ServoSettings::kLabelSize);  // no NUL
  TEST_ASSERT_FALSE(table.load(blob, size));

  // A rejected blob changes nothing.
  TEST_ASSERT_EQUAL_UINT16(1780, table.closedUs(0));
  TEST_ASSERT_EQUAL_STRING("CBI door", table[0].label);
}

// ── SERVO capability ─────────────────────────────────────────────────────────

void test_servo_list_reports_each_servo() {
  Body b;
  b.table.live(1).hasAccel = true;
  b.table.live(1).accel = 30;
  TEST_ASSERT_EQUAL_STRING(
      "CAPI,BODY,SERVO,REC,0,M2,Body/Doors,20,P,1780,1100,226,,held,CBI door\n"
      "CAPI,BODY,SERVO,REC,1,M5,Body/Arms,2,P,1780,650,452,30,idle,Top utility arm\n"
      "CAPI,BODY,SERVO,END\n",
      joined(b.ask("CAPI,BODY,SERVO,LIST?")).c_str());
}

void test_move_in_us_only_moves_the_servo() {
  Body b;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVE,0\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVE,0,1500")).c_str());
  // speed_ms 226 over 680 us: 680 * 40 / 226 = 120.4 -> 121.
  TEST_ASSERT_EQUAL_STRING("servo 2 1500 121\n", joined(b.out.calls).c_str());
  TEST_ASSERT_FALSE(b.flags.cbi);
  TEST_ASSERT_EQUAL_STRING("take control\n", joined(b.io.calls).c_str());
}

void test_move_with_ms_uses_that_speed() {
  Body b;
  b.ask("CAPI,BODY,SERVO,MOVE,1,50%,1130");  // 1130 us in 1130 ms -> speed 40
  TEST_ASSERT_EQUAL_STRING("servo 5 1215 40\n", joined(b.out.calls).c_str());
}

void test_move_outside_the_ends_is_refused() {
  Body b;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,MOVE,0,range\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVE,0,1000")).c_str());
  TEST_ASSERT_TRUE(b.out.calls.empty());
}

void test_move_100_percent_runs_the_panel_open_action() {
  Body b;
  b.flags.data = true;  // so CBI open makes cbiData true
  b.ask("CAPI,BODY,SERVO,MOVE,0,100%");
  TEST_ASSERT_EQUAL_STRING("light CBION\nservo 2 1100 120\n", joined(b.out.calls).c_str());
  TEST_ASSERT_TRUE(b.flags.cbi);
  TEST_ASSERT_TRUE(b.flags.cbiData);
}

void test_move_0_percent_runs_the_panel_close_action() {
  Body b;
  b.flags.cbi = b.flags.data = b.flags.cbiData = true;
  b.ask("CAPI,BODY,SERVO,MOVE,0,0%");
  TEST_ASSERT_EQUAL_STRING("light CBIOFF\nservo 2 1780 100\n", joined(b.out.calls).c_str());
  TEST_ASSERT_FALSE(b.flags.cbi);
  TEST_ASSERT_FALSE(b.flags.cbiData);
}

void test_panel_action_with_ms_uses_that_speed() {
  Body b;
  b.ask("CAPI,BODY,SERVO,MOVE,1,100%,452");  // 1130 us in 452 ms -> 100
  TEST_ASSERT_EQUAL_STRING("servo 5 650 100\n", joined(b.out.calls).c_str());
  TEST_ASSERT_TRUE(b.flags.topArm);
}

void test_moves_100_percent_dispatches_in_one_pass_and_takes_control_once() {
  Body b;
  b.flags.data = true;
  b.flags.bottomArm = true;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVES,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,100%")).c_str());
  TEST_ASSERT_EQUAL_STRING("take control\n", joined(b.io.calls).c_str());
  TEST_ASSERT_EQUAL_STRING("servo 2 1100 120\nservo 5 650 100\nlight CBION\n",
                           joined(b.out.calls).c_str());
  TEST_ASSERT_TRUE(b.flags.cbi);
  TEST_ASSERT_TRUE(b.flags.cbiData);
  TEST_ASSERT_TRUE(b.flags.topArm);
  TEST_ASSERT_TRUE(b.flags.utilityArm);
}

void test_moves_0_percent_dispatches_in_one_pass_and_clears_flags() {
  Body b;
  b.flags.cbi = b.flags.data = b.flags.cbiData = true;
  b.flags.topArm = b.flags.bottomArm = b.flags.utilityArm = true;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVES,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,0%")).c_str());
  TEST_ASSERT_EQUAL_STRING("take control\n", joined(b.io.calls).c_str());
  TEST_ASSERT_EQUAL_STRING("servo 2 1780 100\nservo 5 1780 100\nlight CBIOFF\n",
                           joined(b.out.calls).c_str());
  TEST_ASSERT_FALSE(b.flags.cbi);
  TEST_ASSERT_FALSE(b.flags.cbiData);
  TEST_ASSERT_FALSE(b.flags.topArm);
  TEST_ASSERT_FALSE(b.flags.utilityArm);
}

void test_moves_100_percent_with_ms_uses_per_servo_speed() {
  Body b;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVES,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,100%,452")).c_str());
  TEST_ASSERT_EQUAL_STRING("take control\n", joined(b.io.calls).c_str());
  // servo 0: 680 us in 452 ms -> 61; servo 1: 1130 us in 452 ms -> 100.
  TEST_ASSERT_EQUAL_STRING("servo 2 1100 61\nservo 5 650 100\nlight CBION\n",
                           joined(b.out.calls).c_str());
}

void test_moves_mixed_polarity_percent() {
  Body b;
  b.table.live(0).closedUs = 1500;
  b.table.live(0).openUs = 2200;  // normal polarity (+700 us)
  // servo 1 stays inverted (1780 -> 650, -1130 us).
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVES,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,25%")).c_str());
  TEST_ASSERT_EQUAL_STRING("take control\n", joined(b.io.calls).c_str());
  // servo 0: 1500 + 700*25/100 = 1675 (700 us / 226 ms -> speed 124).
  // servo 1: 1780 - round(1130*25/100) = 1780 - 283 = 1497 (1130 us / 452 ms -> speed 100).
  TEST_ASSERT_EQUAL_STRING("servo 2 1675 124\nservo 5 1497 100\n", joined(b.out.calls).c_str());
  TEST_ASSERT_FALSE(b.flags.cbi);
  TEST_ASSERT_FALSE(b.flags.topArm);
}

void test_moves_in_us_and_range_validation_and_subset_mask() {
  Body b;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVES,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,1500")).c_str());
  TEST_ASSERT_EQUAL_STRING("take control\n", joined(b.io.calls).c_str());
  TEST_ASSERT_EQUAL_STRING("servo 2 1500 121\nservo 5 1500 100\n", joined(b.out.calls).c_str());

  b.out.calls.clear();
  b.io.calls.clear();
  // 1000 us is valid for servo 1 (650..1780) but outside servo 0 (1100..1780).
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,MOVES,-,range\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,1000")).c_str());
  TEST_ASSERT_TRUE(b.out.calls.empty());
  TEST_ASSERT_TRUE(b.io.calls.empty());

  // Subset mask: only servo 1.
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVES,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,2,50%")).c_str());
  TEST_ASSERT_EQUAL_STRING("take control\n", joined(b.io.calls).c_str());
  TEST_ASSERT_EQUAL_STRING("servo 5 1215 100\n", joined(b.out.calls).c_str());
}

void test_easing_tokens_are_accepted_linearly() {
  Body b;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVES,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,50%,,O")).c_str());
  TEST_ASSERT_EQUAL_STRING("servo 2 1440 121\nservo 5 1215 100\n", joined(b.out.calls).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVES,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,50%,500,I")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVES,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,50%,500,B")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,MOVE,0\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVE,0,50%,500,IO")).c_str());
}

void test_arm_open_flag_sets_both_arms_group() {
  DoorFlags flags;
  FakeOutputs out;
  flags.bottomArm = true;
  movePanel(out, flags, kSpecs[1].panel, true, 650, 100);
  TEST_ASSERT_TRUE(flags.topArm);
  TEST_ASSERT_TRUE(flags.utilityArm);
  movePanel(out, flags, kSpecs[1].panel, false, 1780, 100);
  TEST_ASSERT_FALSE(flags.utilityArm);
}

void test_set_changes_the_live_calibration() {
  Body b;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,SET,0\n",
                           joined(b.ask("CAPI,BODY,SERVO,SET,0,OPEN,1150")).c_str());
  TEST_ASSERT_EQUAL_UINT16(1150, b.table.openUs(0));
  b.ask("CAPI,BODY,SERVO,SET,0,SPEED,500");
  TEST_ASSERT_EQUAL_UINT16(500, b.table[0].speedMs);
  b.ask("CAPI,BODY,SERVO,SET,1,LABEL,Gripper arm");
  TEST_ASSERT_EQUAL_STRING("Gripper arm", b.table[1].label);
  b.ask("CAPI,BODY,SERVO,SET,1,GROUP,Body/Front");
  TEST_ASSERT_EQUAL_STRING("Body/Front", b.table[1].group);
  TEST_ASSERT_TRUE(b.board.dirty());
}

void test_set_accel_and_back_to_default() {
  Body b;
  b.ask("CAPI,BODY,SERVO,SET,1,ACCEL,20");
  TEST_ASSERT_TRUE(b.table[1].hasAccel);
  TEST_ASSERT_EQUAL_UINT8(20, b.table[1].accel);
  b.ask("CAPI,BODY,SERVO,SET,1,ACCEL,");
  TEST_ASSERT_FALSE(b.table[1].hasAccel);
}

void test_set_refuses_an_end_outside_the_safe_range() {
  Body b;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,SET,0,range\n",
                           joined(b.ask("CAPI,BODY,SERVO,SET,0,CLOSED,200")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,SET,0,range\n",
                           joined(b.ask("CAPI,BODY,SERVO,SET,0,OPEN,3000")).c_str());
  TEST_ASSERT_EQUAL_UINT16(1780, b.table.closedUs(0));
  TEST_ASSERT_EQUAL_UINT16(1100, b.table.openUs(0));
}

void test_set_bumps_config_rev() {
  Body b;
  const uint16_t before = b.board.configRev();
  b.ask("CAPI,BODY,SERVO,SET,0,SPEED,300");
  TEST_ASSERT_NOT_EQUAL(before, b.board.configRev());
}

void test_home_closes_every_panel() {
  Body b;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,HOME,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,HOME")).c_str());
  TEST_ASSERT_EQUAL_STRING("take control\nclose all\n", joined(b.io.calls).c_str());
}

void test_relax_one_or_all() {
  Body b;
  b.ask("CAPI,BODY,SERVO,RELAX,1");
  b.ask("CAPI,BODY,SERVO,RELAX,*");
  TEST_ASSERT_EQUAL_STRING("take control\nrelax 5\ntake control\nrelax 2\nrelax 5\n",
                           joined(b.io.calls).c_str());
}

void test_reset_restores_firmware_defaults() {
  Body b;
  b.ask("CAPI,BODY,SERVO,SET,0,OPEN,1150");
  b.ask("CAPI,BODY,SERVO,SET,1,OPEN,700");
  b.ask("CAPI,BODY,SERVO,RESET,0");
  TEST_ASSERT_EQUAL_UINT16(1100, b.table.openUs(0));
  TEST_ASSERT_EQUAL_UINT16(700, b.table.openUs(1));
  b.ask("CAPI,BODY,SERVO,RESET,*");
  TEST_ASSERT_EQUAL_UINT16(650, b.table.openUs(1));
}

void test_save_stores_what_load_takes_back() {
  Body b;
  b.ask("CAPI,BODY,SERVO,SET,0,OPEN,1150");
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,SAVE,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,SAVE")).c_str());
  TEST_ASSERT_FALSE(b.board.dirty());
  ServoTable fresh(kDefaults, 2);
  TEST_ASSERT_TRUE(fresh.load(b.io.stored.data(), b.io.stored.size()));
  TEST_ASSERT_EQUAL_UINT16(1150, fresh.openUs(0));
}

void test_save_failure_is_a_storage_error() {
  Body b;
  b.io.storeOk = false;
  b.ask("CAPI,BODY,SERVO,SET,0,OPEN,1150");
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,SAVE,-,storage\n",
                           joined(b.ask("CAPI,BODY,SERVO,SAVE")).c_str());
  TEST_ASSERT_TRUE(b.board.dirty());
}

// The ESTOP latch: MOVE and HOME are refused and nothing moves; RELAX, SET
// and the reads still work.
void test_estop_refuses_move_and_home() {
  Body b;
  b.io.latched = true;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,MOVE,0,stopped\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVE,0,1500")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,MOVE,1,stopped\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVE,1,100%")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,MOVES,-,stopped\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,50%")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,MOVES,-,stopped\n",
                           joined(b.ask("CAPI,BODY,SERVO,MOVES,3,100%")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,ERR,HOME,-,stopped\n",
                           joined(b.ask("CAPI,BODY,SERVO,HOME")).c_str());
  TEST_ASSERT_TRUE(b.out.calls.empty());
  TEST_ASSERT_TRUE(b.io.calls.empty());  // no closeAll, and the arms aren't taken
  TEST_ASSERT_FALSE(b.flags.cbi);
  TEST_ASSERT_FALSE(b.flags.topArm);
}

void test_estop_still_answers_relax_set_and_reads() {
  Body b;
  b.io.latched = true;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,RELAX,-\n",
                           joined(b.ask("CAPI,BODY,SERVO,RELAX,*")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,SERVO,OK,SET,0\n",
                           joined(b.ask("CAPI,BODY,SERVO,SET,0,SPEED,300")).c_str());
  TEST_ASSERT_EQUAL_UINT32(3, b.ask("CAPI,BODY,SERVO,LIST?").size());
  TEST_ASSERT_EQUAL_UINT32(1, b.ask("CAPI,*,WHO?,Z9").size());
  TEST_ASSERT_TRUE(b.out.calls.empty());
}

// ── CMD capability ───────────────────────────────────────────────────────────

void test_command_list_order() {
  Body b;
  // 4 fixed, 2 from the table, 7 :OP, 7 :CL, 2 :SE.
  TEST_ASSERT_EQUAL_UINT8(22, b.commands.commandCount());

  const std::vector<std::string> lines = b.ask("CAPI,BODY,CMD,LIST?");
  const std::string all = joined(lines);
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,CMD,REC,0,,BD:STOP", lines[0].c_str());
  TEST_ASSERT_NOT_NULL(strstr(all.c_str(), "CAPI,BODY,CMD,REC,4,,BD:LDOOR\n"
                                           "CAPI,BODY,CMD,DESC,4,Toggle the left door\n"
                                           "CAPI,BODY,CMD,REC,5,,BD:CANTINA\n"
                                           "CAPI,BODY,CMD,REC,6,,:OP00\n"
                                           "CAPI,BODY,CMD,DESC,6,Open all doors and arms\n"));
  TEST_ASSERT_NOT_NULL(strstr(all.c_str(), "CAPI,BODY,CMD,REC,19,,:CL06\n"
                                           "CAPI,BODY,CMD,DESC,19,Close the data panel door\n"));
  TEST_ASSERT_NOT_NULL(strstr(all.c_str(), "CAPI,BODY,CMD,REC,21,,:SE01\n"
                                           "CAPI,BODY,CMD,DESC,21,Scream sequence\n"
                                           "CAPI,BODY,CMD,END\n"));
}

void test_caps_reports_both_capabilities() {
  Body b;
  const std::string all = joined(b.ask("CAPI,BODY,CAPS?"));
  TEST_ASSERT_NOT_NULL(strstr(all.c_str(), "CAPI,BODY,CAPS,CAP,SERVO,1,2\n"));
  TEST_ASSERT_NOT_NULL(strstr(all.c_str(), "CAPI,BODY,CAPS,CAP,CMD,1,22\n"));
  TEST_ASSERT_NOT_NULL(strstr(all.c_str(), "CAPI,BODY,CAPS,CAP,WIFIAP,2\n"));
  TEST_ASSERT_NOT_NULL(strstr(all.c_str(), "CAPI,BODY,CAPS,CAP,OTA,1\n"));
  TEST_ASSERT_NULL(strstr(all.c_str(), "CAPI,BODY,CAPS,CAP,WIFIAP,1\n"));
}

// ── WIFIAP v2 capability ─────────────────────────────────────────────────────

void test_wifiap_status_off_by_default_reports_ssid_without_ip() {
  Body b;
  TEST_ASSERT_EQUAL_STRING(
      "CAPI,BODY,WIFIAP,STAT,off,BodyController,\n"
      "CAPI,BODY,WIFIAP,END\n",
      joined(b.ask("CAPI,BODY,WIFIAP,STATUS?")).c_str());
}

void test_wifiap_on_and_off_toggle_without_changing_config_rev() {
  Body b;
  const uint16_t rev = b.board.configRev();
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,WIFIAP,OK,ON,-\n",
                           joined(b.ask("CAPI,BODY,WIFIAP,ON")).c_str());
  TEST_ASSERT_EQUAL_STRING(
      "CAPI,BODY,WIFIAP,STAT,on,BodyController,192.168.4.1\n"
      "CAPI,BODY,WIFIAP,END\n",
      joined(b.ask("CAPI,BODY,WIFIAP,STATUS?")).c_str());
  TEST_ASSERT_EQUAL_UINT16(rev, b.board.configRev());
  TEST_ASSERT_FALSE(b.board.dirty());

  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,WIFIAP,OK,OFF,-\n",
                           joined(b.ask("CAPI,BODY,WIFIAP,OFF")).c_str());
  TEST_ASSERT_EQUAL_STRING(
      "CAPI,BODY,WIFIAP,STAT,off,BodyController,\n"
      "CAPI,BODY,WIFIAP,END\n",
      joined(b.ask("CAPI,BODY,WIFIAP,STATUS?")).c_str());
  TEST_ASSERT_EQUAL_UINT16(rev, b.board.configRev());
  TEST_ASSERT_FALSE(b.board.dirty());
  TEST_ASSERT_EQUAL_STRING("ap on\nap off\n", joined(b.wifiApIo.calls).c_str());
}

void test_wifiap_on_failure_reports_error() {
  Body b;
  b.wifiApIo.enableOk = false;
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,WIFIAP,ERR,ON,-,unknown\n",
                           joined(b.ask("CAPI,BODY,WIFIAP,ON")).c_str());
  TEST_ASSERT_FALSE(b.wifiApIo.enabled);
}

void test_estop_still_answers_wifiap() {
  Body b;
  b.io.latched = true;
  TEST_ASSERT_EQUAL_STRING(
      "CAPI,BODY,WIFIAP,STAT,off,BodyController,\n"
      "CAPI,BODY,WIFIAP,END\n",
      joined(b.ask("CAPI,BODY,WIFIAP,STATUS?")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,WIFIAP,OK,ON,-\n",
                           joined(b.ask("CAPI,BODY,WIFIAP,ON")).c_str());
  TEST_ASSERT_EQUAL_STRING("CAPI,BODY,WIFIAP,OK,OFF,-\n",
                           joined(b.ask("CAPI,BODY,WIFIAP,OFF")).c_str());
}

void test_caps_declares_the_bd_prefix_only() {
  Body b;
  const std::string all = joined(b.ask("CAPI,BODY,CAPS?"));
  TEST_ASSERT_NOT_NULL(strstr(all.c_str(), "CAPI,BODY,CAPS,PREFIX,BD:\nCAPI,BODY,CAPS,END\n"));
  TEST_ASSERT_NULL(strstr(all.c_str(), "PREFIX,:\n"));
}

// ── Link: paths, the roll call and pacing ────────────────────────────────────

const uint8_t kMesh = 7;  // a mesh sender's WCB id

class FakeSink : public CapiSink {
 public:
  unsigned long t = 1000;
  bool serialReady = true;
  bool meshReady = true;
  uint16_t delay = 100;
  std::vector<std::string> sent;  // "<origin>: <line without checksum>"

  unsigned long now() override { return t; }
  bool canSend(uint8_t origin) override {
    return origin == kSerialOrigin ? serialReady : meshReady;
  }
  void send(uint8_t origin, const char* line, size_t size) override {
    sent.push_back(std::to_string(origin) + ": " + body(std::string(line, size)));
  }
  uint16_t rollCallDelay() override { return delay; }
};

struct LinkRig {
  Body b;
  FakeSink sink;
  CapiLink link{b.board, sink};
};

void test_roll_call_waits_for_its_delay() {
  LinkRig r;
  r.link.handle("CAPI,*,WHO?,A1", kSerialOrigin);
  TEST_ASSERT_TRUE(r.sink.sent.empty());
  r.sink.t += 99;
  r.link.poll();
  TEST_ASSERT_TRUE(r.sink.sent.empty());
  r.sink.t += 1;
  r.link.poll();
  TEST_ASSERT_EQUAL_STRING(
      "0: CAPI,BODY,CAPS,HERE,A1,1,Body Controller,2.0.0+gabc1234,2026-12-16,100\n",
      joined(r.sink.sent).c_str());
  TEST_ASSERT_EQUAL(CapiPath::kSerial, r.link.activePath());
}

void test_a_roll_call_copy_on_the_other_path_is_ignored() {
  LinkRig r;
  r.sink.delay = 0;
  r.link.handle("CAPI,*,WHO?,A1", kMesh);
  r.link.handle("CAPI,*,WHO?,A1", kSerialOrigin);  // the WCB's copy, later
  TEST_ASSERT_EQUAL_UINT32(1, r.sink.sent.size());
  TEST_ASSERT_EQUAL_STRING("7: CAPI,BODY,CAPS,HERE,A1,1,Body Controller,2.0.0+gabc1234,"
                           "2026-12-16,100",
                           r.sink.sent[0].c_str());
  TEST_ASSERT_EQUAL(CapiPath::kMesh, r.link.activePath());
}

void test_requests_are_taken_only_from_the_active_path() {
  LinkRig r;
  r.sink.delay = 0;
  r.link.handle("CAPI,*,WHO?,A1", kMesh);
  TEST_ASSERT_EQUAL(LineAction::Ignore,
                    r.link.classify("CAPI,BODY,SERVO,MOVE,0,50%", kSerialOrigin));
  TEST_ASSERT_EQUAL(LineAction::Preempt, r.link.classify("CAPI,BODY,SERVO,MOVE,0,50%", kMesh));

  // A late copy of a move on UART0 doesn't move anything.
  r.link.handle("CAPI,BODY,SERVO,MOVE,0,50%", kSerialOrigin);
  TEST_ASSERT_TRUE(r.b.out.calls.empty());
  // Another mesh sender is the same path.
  r.link.handle("CAPI,BODY,SERVO,MOVE,0,50%", 3);
  TEST_ASSERT_EQUAL_UINT32(1, r.b.out.calls.size());
}

void test_before_a_roll_call_either_path_is_taken() {
  LinkRig r;
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,CAPS?", kSerialOrigin));
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,CAPS?", kMesh));
}

// A malformed roll call to this board is answered (ERR) on either path.
void test_a_bad_roll_call_is_answered_on_either_path() {
  LinkRig r;
  r.sink.delay = 0;
  r.link.handle("CAPI,*,WHO?,A1", kMesh);
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,WHO?", kSerialOrigin));
  r.sink.sent.clear();
  r.link.handle("CAPI,BODY,WHO?", kSerialOrigin);
  TEST_ASSERT_EQUAL_STRING("0: CAPI,BODY,CAPS,ERR,WHO?,-,syntax\n", joined(r.sink.sent).c_str());
}

void test_a_new_roll_call_can_move_the_active_path() {
  LinkRig r;
  r.sink.delay = 0;
  r.link.handle("CAPI,*,WHO?,A1", kMesh);
  r.link.handle("CAPI,BODY,WHO?,B2", kSerialOrigin);
  TEST_ASSERT_EQUAL(CapiPath::kSerial, r.link.activePath());
}

void test_classify() {
  LinkRig r;
  TEST_ASSERT_EQUAL(LineAction::Preempt, r.link.classify("CAPI,BODY,SERVO,HOME", 0));
  TEST_ASSERT_EQUAL(LineAction::Preempt, r.link.classify("CAPI,BODY,SERVO,MOVES,3,100%", 0));
  TEST_ASSERT_EQUAL(LineAction::Preempt, r.link.classify("CAPI,BODY,SERVO,MOVES,3,50%,,IO", 0));
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,SERVO,MOVES,0,50%", 0));
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,SERVO,MOVES,3,50%,500,X", 0));
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,SERVO,LIST?", 0));
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,SERVO,SET,0,SPEED,9", 0));
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,WIFIAP,STATUS?", 0));
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,WIFIAP,ON", 0));
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,WIFIAP,OFF", 0));
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,*,WHO?,A1", 0));
  TEST_ASSERT_EQUAL(LineAction::Ignore, r.link.classify("CAPI,DOME,SERVO,HOME", 0));
  TEST_ASSERT_EQUAL(LineAction::Ignore, r.link.classify("CAPI,DOME,WIFIAP,ON", 0));
  TEST_ASSERT_EQUAL(LineAction::Ignore, r.link.classify("BD:CANTINA", 0));
  // A bad checksum: ignored, like a line for another board.
  TEST_ASSERT_EQUAL(LineAction::Ignore, r.link.classify("CAPI,BODY,SERVO,HOME*00", 0));
  // Malformed but ours: answered with ERR, inline.
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,SERVO,MOVE,0,xx", 0));
}

void test_a_long_reply_waits_for_the_link() {
  LinkRig r;
  r.sink.meshReady = false;
  r.link.handle("CAPI,BODY,SERVO,LIST?", kMesh);
  r.link.poll();
  TEST_ASSERT_TRUE(r.sink.sent.empty());

  r.sink.meshReady = true;
  r.link.poll();
  TEST_ASSERT_EQUAL_STRING(
      "7: CAPI,BODY,SERVO,REC,0,M2,Body/Doors,20,P,1780,1100,226,,held,CBI door\n"
      "7: CAPI,BODY,SERVO,REC,1,M5,Body/Arms,2,P,1780,650,452,,idle,Top utility arm\n"
      "7: CAPI,BODY,SERVO,END\n",
      joined(r.sink.sent).c_str());
}

// A sink that takes one line per poll(), like the mesh's spacing.
class OneLineSink : public FakeSink {
 public:
  bool room = false;
  bool canSend(uint8_t) override { return room; }
  void send(uint8_t origin, const char* line, size_t size) override {
    FakeSink::send(origin, line, size);
    room = false;
  }
};

void test_reply_lines_are_rebuilt_one_at_a_time() {
  Body b;
  OneLineSink sink;
  CapiLink link(b.board, sink);
  link.handle("CAPI,BODY,CMD,LIST?", kSerialOrigin);
  size_t polls = 0;
  while (polls < 100) {
    sink.room = true;
    link.poll();
    polls++;
    if (!sink.sent.empty() && sink.sent.back() == "0: CAPI,BODY,CMD,END") break;
  }
  // 22 RECs, 21 DESCs (CANTINA has none) and END: one line per poll.
  TEST_ASSERT_EQUAL_UINT32(44, sink.sent.size());
  TEST_ASSERT_EQUAL_UINT32(44, polls);
}

void test_a_new_request_replaces_a_reply_in_progress() {
  LinkRig r;
  r.sink.serialReady = false;
  r.link.handle("CAPI,BODY,CMD,LIST?", kSerialOrigin);
  r.link.handle("CAPI,BODY,SERVO,LIST?,1", kSerialOrigin);
  r.sink.serialReady = true;
  r.link.poll();
  TEST_ASSERT_EQUAL_STRING(
      "0: CAPI,BODY,SERVO,REC,1,M5,Body/Arms,2,P,1780,650,452,,idle,Top utility arm\n"
      "0: CAPI,BODY,SERVO,END\n",
      joined(r.sink.sent).c_str());
}

// Regression: the late copy of a roll call has nothing to say, and must not
// cancel a reply still being sent.
void test_a_roll_call_copy_does_not_cancel_a_reply() {
  LinkRig r;
  r.sink.delay = 0;
  r.link.handle("CAPI,*,WHO?,A1", kSerialOrigin);
  r.sink.sent.clear();
  r.sink.serialReady = false;
  r.link.handle("CAPI,BODY,SERVO,LIST?", kSerialOrigin);
  r.link.handle("CAPI,*,WHO?,A1", kMesh);  // the copy
  r.sink.serialReady = true;
  r.link.poll();
  TEST_ASSERT_EQUAL_UINT32(3, r.sink.sent.size());
}

void test_losing_a_path_forgets_it() {
  LinkRig r;
  r.sink.delay = 50;
  r.link.handle("CAPI,*,WHO?,A1", kMesh);
  r.link.pathLost(CapiPath::kMesh);
  TEST_ASSERT_EQUAL(CapiPath::kNone, r.link.activePath());
  r.sink.t += 100;
  r.link.poll();
  TEST_ASSERT_TRUE(r.sink.sent.empty());  // the HERE for the mesh is dropped
  TEST_ASSERT_EQUAL(LineAction::Inline, r.link.classify("CAPI,BODY,CAPS?", kSerialOrigin));
}

void test_losing_the_other_path_keeps_the_active_one() {
  LinkRig r;
  r.sink.delay = 0;
  r.link.handle("CAPI,*,WHO?,A1", kSerialOrigin);
  r.link.pathLost(CapiPath::kMesh);
  TEST_ASSERT_EQUAL(CapiPath::kSerial, r.link.activePath());
}

// ── CommandRunner with CAPI and mesh lines ───────────────────────────────────

static bool knownBd(const char* name) {
  return strcmp(name, "CANTINA") == 0 || strcmp(name, "LDOOR") == 0;
}

// UART0 bytes and queued mesh lines; CAPI lines classified by a real link.
class RunnerRig : public RunnerIO {
 public:
  LinkRig capi;
  CommandRunner runner{*this, knownBd};
  unsigned long t = 0;
  std::string serial;
  size_t next = 0;
  std::vector<std::pair<uint8_t, std::string>> mesh;
  std::vector<std::string> log;

  unsigned long now() override { return t; }
  int readByte() override { return next < serial.size() ? serial[next++] : -1; }
  void idle() override {
    t++;
    if (t == 100) serial += "CAPI,BODY,SERVO,LIST?,0\n";  // inline: no interruption
    if (t == 200) mesh.push_back({kMesh, "CAPI,BODY,SERVO,MOVE,1,50%"});
  }
  void dispatch(const char* line, uint8_t origin) override {
    log.push_back("run " + std::to_string(origin) + " " + line + " @" + std::to_string(t));
    if (CapiLink::isCapi(line)) {
      capi.link.handle(line, origin);
    } else if (strcmp(line, "BD:CANTINA") == 0) {
      if (runner.wait(15000)) log.push_back("done BD:CANTINA");
    }
  }
  void estop() override { log.push_back("estop"); }
  void cleanup() override { log.push_back("cleanup @" + std::to_string(t)); }
  bool nextLine(char* line, uint8_t& origin) override {
    if (mesh.empty()) return false;
    strcpy(line, mesh.front().second.c_str());
    origin = mesh.front().first;
    mesh.erase(mesh.begin());
    return true;
  }
  LineAction classifyCapi(const char* line, uint8_t origin) override {
    return capi.link.classify(line, origin);
  }
};

void test_mesh_lines_reach_the_dispatcher_with_their_sender() {
  RunnerRig r;
  r.mesh.push_back({kMesh, "CAPI,BODY,CAPS?"});
  r.runner.poll();
  TEST_ASSERT_EQUAL_STRING("run 7 CAPI,BODY,CAPS? @0\n", joined(r.log).c_str());
}

void test_only_capi_lines_are_taken_from_the_mesh() {
  RunnerRig r;
  r.mesh.push_back({kMesh, "BD:CANTINA"});
  r.runner.poll();
  TEST_ASSERT_TRUE(r.log.empty());
}

void test_wifiap_works_over_mesh_link() {
  LinkRig r;
  r.link.handle("CAPI,BODY,WIFIAP,STATUS?", kMesh);
  r.link.handle("CAPI,BODY,WIFIAP,ON", kMesh);
  TEST_ASSERT_EQUAL_STRING(
      "7: CAPI,BODY,WIFIAP,STAT,off,BodyController,\n"
      "7: CAPI,BODY,WIFIAP,END\n"
      "7: CAPI,BODY,WIFIAP,OK,ON,-\n",
      joined(r.sink.sent).c_str());
}

void test_a_capi_move_interrupts_a_sequence_and_a_list_does_not() {
  RunnerRig r;
  r.serial = "BD:CANTINA\n";
  r.runner.poll();
  TEST_ASSERT_EQUAL_STRING(
      "run 0 BD:CANTINA @0\n"
      "run 0 CAPI,BODY,SERVO,LIST?,0 @100\n"  // answered mid-sequence
      "cleanup @200\n"                         // the move interrupts it
      "run 7 CAPI,BODY,SERVO,MOVE,1,50% @200\n",
      joined(r.log).c_str());
  TEST_ASSERT_EQUAL_STRING("servo 5 1215 100\n", joined(r.capi.b.out.calls).c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_percent_to_pulse_either_way_round);
  RUN_TEST(test_maestro_speed_for_travel_time);
  RUN_TEST(test_travel_ms_is_the_inverse);
  RUN_TEST(test_clamp_holds_moves_inside_the_ends);
  RUN_TEST(test_reset_restores_defaults);
  RUN_TEST(test_save_and_load_round_trip);
  RUN_TEST(test_save_needs_room);
  RUN_TEST(test_load_rejects_a_blob_it_cant_trust);
  RUN_TEST(test_servo_list_reports_each_servo);
  RUN_TEST(test_move_in_us_only_moves_the_servo);
  RUN_TEST(test_move_with_ms_uses_that_speed);
  RUN_TEST(test_move_outside_the_ends_is_refused);
  RUN_TEST(test_move_100_percent_runs_the_panel_open_action);
  RUN_TEST(test_move_0_percent_runs_the_panel_close_action);
  RUN_TEST(test_panel_action_with_ms_uses_that_speed);
  RUN_TEST(test_moves_100_percent_dispatches_in_one_pass_and_takes_control_once);
  RUN_TEST(test_moves_0_percent_dispatches_in_one_pass_and_clears_flags);
  RUN_TEST(test_moves_100_percent_with_ms_uses_per_servo_speed);
  RUN_TEST(test_moves_mixed_polarity_percent);
  RUN_TEST(test_moves_in_us_and_range_validation_and_subset_mask);
  RUN_TEST(test_easing_tokens_are_accepted_linearly);
  RUN_TEST(test_arm_open_flag_sets_both_arms_group);
  RUN_TEST(test_set_changes_the_live_calibration);
  RUN_TEST(test_set_accel_and_back_to_default);
  RUN_TEST(test_set_refuses_an_end_outside_the_safe_range);
  RUN_TEST(test_set_bumps_config_rev);
  RUN_TEST(test_home_closes_every_panel);
  RUN_TEST(test_relax_one_or_all);
  RUN_TEST(test_reset_restores_firmware_defaults);
  RUN_TEST(test_save_stores_what_load_takes_back);
  RUN_TEST(test_save_failure_is_a_storage_error);
  RUN_TEST(test_estop_refuses_move_and_home);
  RUN_TEST(test_estop_still_answers_relax_set_and_reads);
  RUN_TEST(test_command_list_order);
  RUN_TEST(test_caps_reports_both_capabilities);
  RUN_TEST(test_wifiap_status_off_by_default_reports_ssid_without_ip);
  RUN_TEST(test_wifiap_on_and_off_toggle_without_changing_config_rev);
  RUN_TEST(test_wifiap_on_failure_reports_error);
  RUN_TEST(test_estop_still_answers_wifiap);
  RUN_TEST(test_caps_declares_the_bd_prefix_only);
  RUN_TEST(test_roll_call_waits_for_its_delay);
  RUN_TEST(test_a_roll_call_copy_on_the_other_path_is_ignored);
  RUN_TEST(test_requests_are_taken_only_from_the_active_path);
  RUN_TEST(test_before_a_roll_call_either_path_is_taken);
  RUN_TEST(test_a_bad_roll_call_is_answered_on_either_path);
  RUN_TEST(test_a_new_roll_call_can_move_the_active_path);
  RUN_TEST(test_classify);
  RUN_TEST(test_a_long_reply_waits_for_the_link);
  RUN_TEST(test_reply_lines_are_rebuilt_one_at_a_time);
  RUN_TEST(test_a_new_request_replaces_a_reply_in_progress);
  RUN_TEST(test_a_roll_call_copy_does_not_cancel_a_reply);
  RUN_TEST(test_losing_a_path_forgets_it);
  RUN_TEST(test_losing_the_other_path_keeps_the_active_one);
  RUN_TEST(test_mesh_lines_reach_the_dispatcher_with_their_sender);
  RUN_TEST(test_only_capi_lines_are_taken_from_the_mesh);
  RUN_TEST(test_wifiap_works_over_mesh_link);
  RUN_TEST(test_a_capi_move_interrupts_a_sequence_and_a_list_does_not);
  return UNITY_END();
}
