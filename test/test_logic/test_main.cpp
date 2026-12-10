// Native tests for the hardware-free logic in src/logic/.
#include <unity.h>

#include <string.h>

#include <string>
#include <vector>

#include "logic/arm_trigger.h"
#include "logic/body_pose.h"
#include "logic/command_runner.h"
#include "logic/line_reader.h"
#include "logic/maestro_timing.h"

// ── Fakes ────────────────────────────────────────────────────────────────────

static bool fakeKnownBd(const char* name) {
  if (ArmTriggers::isCommand(name)) return true;  // as isKnownBdCommand() does
  static const char* const known[] = {"CANTINA", "SHORT", "HAPPY", "RESET"};
  for (const char* k : known) {
    if (strcmp(name, k) == 0) return true;
  }
  return false;
}

struct TimedByte {
  unsigned long at;
  char c;
};

// A serial line and clock. Time only moves in idle(), one millisecond per
// call, so a wait of N ms takes N idle() calls.
class FakeIO : public RunnerIO {
 public:
  CommandRunner runner{*this, fakeKnownBd};
  unsigned long t = 0;
  std::vector<TimedByte> input;
  size_t next = 0;
  std::vector<std::string> log;  // what happened, in order

  void send(unsigned long at, const char* text) {
    for (const char* p = text; *p; p++) input.push_back({at, *p});
  }

  unsigned long now() override { return t; }
  int readByte() override {
    if (next < input.size() && input[next].at <= t) return input[next++].c;
    return -1;
  }
  void idle() override { t++; }
  void estop() override { log.push_back("estop"); }
  void cleanup() override { log.push_back("cleanup"); }

  // Fake commands: CANTINA waits 15 s, SHORT waits 50 ms; each logs when it
  // finishes, so an interrupted one shows no "done".
  void dispatch(const char* line) override {
    log.push_back(std::string("run ") + line + " @" + std::to_string(t));
    if (strcmp(line, "BD:CANTINA") == 0 || strcmp(line, ":SE01") == 0) {
      if (runner.wait(15000)) log.push_back(std::string("done ") + line);
    } else if (strcmp(line, "BD:SHORT") == 0) {
      if (runner.wait(50)) log.push_back("done BD:SHORT");
    }
  }

  // Polls the way loop() does until the input is used up and time passes `until`.
  void runUntil(unsigned long until) {
    while (t < until) {
      runner.poll();
      t++;
    }
  }
};

static void assertLog(const std::vector<std::string>& expected, const FakeIO& io) {
  std::string want, got;
  for (const auto& s : expected) want += s + "\n";
  for (const auto& s : io.log) got += s + "\n";
  TEST_ASSERT_EQUAL_STRING(want.c_str(), got.c_str());
}

class FakeOutputs : public BodyOutputs {
 public:
  std::vector<std::string> calls;
  void moveServo(uint8_t ch, uint16_t pos, uint8_t speed) override {
    calls.push_back("servo " + std::to_string(ch) + " " + std::to_string(pos) + " " +
                    std::to_string(speed));
  }
  void panelLight(const char* cmd) override { calls.push_back(std::string("light ") + cmd); }
  void busCommand(const char* cmd) override { calls.push_back(std::string("bus ") + cmd); }
  void stopSound() override { calls.push_back("sound off"); }
  void statusLed(bool on) override { calls.push_back(on ? "led on" : "led off"); }
};

static const ServoTarget kRest[] = {
  {5, 1780, 35}, {4, 1800, 35}, {0, 1500, 100},
  {1, 2000, 100}, {2, 1780, 100}, {3, 1950, 100},
};
static const ServoTarget kOpen[] = {
  {5, 650, 45}, {4, 750, 45}, {0, 2200, 120},
  {1, 1430, 120}, {2, 1100, 120}, {3, 950, 120},
};

static bool allFlags(const DoorFlags& f, bool v) {
  return f.utilityArm == v && f.topArm == v && f.bottomArm == v && f.left == v &&
         f.right == v && f.cbi == v && f.data == v && f.doors == v && f.cbiData == v;
}

// ── LineReader ───────────────────────────────────────────────────────────────

static bool feedAll(LineReader& r, const char* s) {
  bool done = false;
  for (const char* p = s; *p; p++) done = r.feed(*p);
  return done;
}

void test_reader_returns_line_on_cr_or_lf() {
  LineReader r;
  TEST_ASSERT_TRUE(feedAll(r, "BD:HAPPY\r"));
  TEST_ASSERT_EQUAL_STRING("BD:HAPPY", r.line());
  TEST_ASSERT_TRUE(feedAll(r, "CB10000\n"));
  TEST_ASSERT_EQUAL_STRING("CB10000", r.line());
}

void test_reader_skips_empty_lines() {
  LineReader r;
  TEST_ASSERT_FALSE(r.feed('\r'));
  TEST_ASSERT_FALSE(r.feed('\n'));
  TEST_ASSERT_TRUE(feedAll(r, "BD:SHORT\r"));
  TEST_ASSERT_EQUAL_STRING("BD:SHORT", r.line());
  TEST_ASSERT_FALSE(r.feed('\n'));  // the \n of a \r\n pair is not a second line
}

void test_reader_holds_longest_bd_command() {
  LineReader r;
  TEST_ASSERT_TRUE(feedAll(r, "BD:BATTLEALARM\r"));
  TEST_ASSERT_EQUAL_STRING("BD:BATTLEALARM", r.line());
  TEST_ASSERT_TRUE(feedAll(r, "BD:CBIDATADOOR\r"));
  TEST_ASSERT_EQUAL_STRING("BD:CBIDATADOOR", r.line());
}

void test_reader_drops_overlong_line_whole() {
  LineReader r;
  std::string longLine = "BD:" + std::string(LineReader::kMaxLine, 'X') + "\r";
  TEST_ASSERT_FALSE(feedAll(r, longLine.c_str()));
  // The next line is unaffected.
  TEST_ASSERT_TRUE(feedAll(r, "BD:HAPPY\r"));
  TEST_ASSERT_EQUAL_STRING("BD:HAPPY", r.line());
}

// ── classifyLine ─────────────────────────────────────────────────────────────

void test_classify() {
  TEST_ASSERT_TRUE(classifyLine("BD:ESTOP", fakeKnownBd) == LineAction::Estop);
  TEST_ASSERT_TRUE(classifyLine("BD:STOP", fakeKnownBd) == LineAction::Stop);
  TEST_ASSERT_TRUE(classifyLine("BD:CANTINA", fakeKnownBd) == LineAction::Preempt);
  TEST_ASSERT_TRUE(classifyLine("BD:NOPE", fakeKnownBd) == LineAction::Ignore);
  TEST_ASSERT_TRUE(classifyLine("BD:WIFI1", fakeKnownBd) == LineAction::Inline);
  TEST_ASSERT_TRUE(classifyLine("CB10000", fakeKnownBd) == LineAction::Inline);
  TEST_ASSERT_TRUE(classifyLine("DP00000", fakeKnownBd) == LineAction::Inline);
  TEST_ASSERT_TRUE(classifyLine(":OP01", fakeKnownBd) == LineAction::Preempt);
  TEST_ASSERT_TRUE(classifyLine(":CL00", fakeKnownBd) == LineAction::Preempt);
  TEST_ASSERT_TRUE(classifyLine(":SE01", fakeKnownBd) == LineAction::Preempt);
  TEST_ASSERT_TRUE(classifyLine("dome=seqon,12", fakeKnownBd) == LineAction::Ignore);
  TEST_ASSERT_TRUE(classifyLine("dome=seqoff", fakeKnownBd) == LineAction::Ignore);
}

// ── CommandRunner ────────────────────────────────────────────────────────────

void test_idle_command_runs_to_completion() {
  FakeIO io;
  io.send(0, "BD:SHORT\r");
  io.runUntil(100);
  assertLog({"run BD:SHORT @0", "done BD:SHORT"}, io);
}

// The new command must run as soon as the old sequence unwinds, not when it
// would have finished on its own (the pendingLine delay from 20c809f).
void test_new_command_interrupts_sequence_immediately() {
  FakeIO io;
  io.send(0, "BD:CANTINA\r");
  io.send(100, "BD:HAPPY\r");
  io.runUntil(200);
  assertLog({"run BD:CANTINA @0", "cleanup", "run BD:HAPPY @100"}, io);
}

void test_stop_interrupts_and_is_only_cleanup() {
  FakeIO io;
  io.send(0, "BD:CANTINA\r");
  io.send(100, "BD:STOP\r");
  io.runUntil(200);
  assertLog({"run BD:CANTINA @0", "cleanup"}, io);
}

void test_stop_when_idle_still_cleans_up() {
  FakeIO io;
  io.send(0, "BD:STOP\r");
  io.runUntil(10);
  assertLog({"cleanup"}, io);
}

void test_estop_mid_sequence_does_not_clean_up() {
  FakeIO io;
  io.send(0, "BD:CANTINA\r");
  io.send(100, "BD:ESTOP\r");
  io.runUntil(200);
  assertLog({"run BD:CANTINA @0", "estop"}, io);
}

void test_inline_lines_run_without_interrupting() {
  FakeIO io;
  io.send(0, "BD:SHORT\r");
  io.send(10, "CB10000\r");
  io.send(20, "BD:WIFI1\r");
  io.runUntil(100);
  assertLog({"run BD:SHORT @0", "run CB10000 @10", "run BD:WIFI1 @20", "done BD:SHORT"}, io);
}

void test_unknown_and_dome_lines_are_ignored_mid_sequence() {
  FakeIO io;
  io.send(0, "BD:SHORT\r");
  io.send(10, "BD:NOPE\r");
  io.send(20, "dome=seqon,12\r");
  io.runUntil(100);
  assertLog({"run BD:SHORT @0", "done BD:SHORT"}, io);
}

void test_marcduino_interrupts_sequence() {
  FakeIO io;
  io.send(0, "BD:SHORT\r");
  io.send(10, ":SE01\r");
  io.send(30, "BD:HAPPY\r");
  io.runUntil(100);
  assertLog({"run BD:SHORT @0", "cleanup", "run :SE01 @10", "cleanup", "run BD:HAPPY @30"}, io);
}

// Regression: checkForEstop() and readSerial() had separate buffers, so a
// line that began during a sequence and finished after it was split in two
// and both halves were lost.
void test_line_split_across_sequence_end_arrives_whole() {
  FakeIO io;
  io.send(0, "BD:SHORT\r");
  io.send(40, "BD:HA");   // read by the sequence's wait
  io.send(60, "PPY\r");   // read by the idle loop after SHORT finished at 50
  io.runUntil(100);
  assertLog({"run BD:SHORT @0", "done BD:SHORT", "run BD:HAPPY @60"}, io);
}

void test_line_split_across_sequence_start_arrives_whole() {
  FakeIO io;
  io.send(0, "BD:CANTINA\rBD:HA");  // the idle loop reads the start of HAPPY
  io.send(10, "PPY\r");             // the sequence's wait reads the rest
  io.runUntil(100);
  assertLog({"run BD:CANTINA @0", "cleanup", "run BD:HAPPY @10"}, io);
}

void test_wait_returns_false_until_interruption_handled() {
  FakeIO io;
  io.send(0, "BD:HAPPY\r");
  TEST_ASSERT_FALSE(io.runner.wait(100));  // e.g. setup()'s resetServos()
  TEST_ASSERT_FALSE(io.runner.wait(100));  // later waits don't move on either
  io.runner.poll();
  assertLog({"cleanup", "run BD:HAPPY @0"}, io);
  TEST_ASSERT_TRUE(io.runner.wait(5));
}

// ── Body pose and abort cleanup ──────────────────────────────────────────────

// Regression: OPENALL, resetServos() and :OP00/:CL00 set their flags after
// the wait, so an interrupted wait left them stale. moveAllPanels() sets them
// with the targets, before the caller waits.
void test_move_all_panels_sets_flags_with_targets() {
  FakeOutputs out;
  DoorFlags flags;
  moveAllPanels(out, flags, kOpen, 6, true);
  TEST_ASSERT_TRUE(allFlags(flags, true));
  TEST_ASSERT_EQUAL(7, out.calls.size());
  TEST_ASSERT_EQUAL_STRING("servo 5 650 45", out.calls[0].c_str());
  TEST_ASSERT_EQUAL_STRING("light ALLON", out.calls[6].c_str());

  out.calls.clear();
  moveAllPanels(out, flags, kRest, 6, false);
  TEST_ASSERT_TRUE(allFlags(flags, false));
  TEST_ASSERT_EQUAL_STRING("light ALLOFF", out.calls[6].c_str());
}

void test_abort_cleanup_resets_everything() {
  FakeOutputs out;
  DoorFlags flags;
  flags.setAll(true);
  flags.left = false;  // a mixed, mid-sequence state
  PeriscopeTracker peri;
  abortCleanup(out, flags, kRest, 6, peri, 1000);

  TEST_ASSERT_TRUE(allFlags(flags, false));
  std::vector<std::string> expected = {
    "light SCHEME CLASSIC", "light PERSONALITY NORMAL", "light CBIMODE 0",
    "servo 5 1780 35", "servo 4 1800 35", "servo 0 1500 100",
    "servo 1 2000 100", "servo 2 1780 100", "servo 3 1950 100",
    "light ALLOFF", "sound off", "led off",
  };
  TEST_ASSERT_EQUAL(expected.size(), out.calls.size());
  for (size_t i = 0; i < expected.size(); i++) {
    TEST_ASSERT_EQUAL_STRING(expected[i].c_str(), out.calls[i].c_str());
  }
}

void test_abort_cleanup_homes_periscope_only_while_routine_running() {
  FakeOutputs out;
  DoorFlags flags;
  PeriscopeTracker peri;

  peri.started(1000, 24000);
  abortCleanup(out, flags, kRest, 6, peri, 5000);
  TEST_ASSERT_EQUAL_STRING("bus :PH", out.calls.back().c_str());

  // Already homed once: a second stop doesn't bounce it.
  out.calls.clear();
  abortCleanup(out, flags, kRest, 6, peri, 6000);
  TEST_ASSERT_EQUAL_STRING("led off", out.calls.back().c_str());

  // Routine over: its own :PH lowered the periscope.
  out.calls.clear();
  peri.started(1000, 24000);
  abortCleanup(out, flags, kRest, 6, peri, 25000);
  TEST_ASSERT_EQUAL_STRING("led off", out.calls.back().c_str());
}

void test_periscope_tracker_survives_millis_wrap() {
  PeriscopeTracker peri;
  peri.started(0xFFFFFF00UL, 24000);
  TEST_ASSERT_TRUE(peri.takeNeedsHome(0x00000100UL));
}

// ── Utility-arm trigger ──────────────────────────────────────────────────────

// The real arm positions from config.h: both open below close.
static const ArmServo kTopArm = {5, 1780, 650};
static const ArmServo kBottomArm = {4, 1800, 750};
static const uint8_t kArmSpeed = 100;  // UTILITYARMSSPEED

static void assertParses(const char* s, uint8_t expected) {
  uint8_t pct = 0xEE;
  TEST_ASSERT_TRUE_MESSAGE(ArmTrigger::parsePercent(s, pct), s);
  TEST_ASSERT_EQUAL_UINT8(expected, pct);
}

static void assertRejects(const char* s) {
  uint8_t pct = 0xEE;
  TEST_ASSERT_FALSE_MESSAGE(ArmTrigger::parsePercent(s, pct), s == nullptr ? "null" : s);
  TEST_ASSERT_EQUAL_UINT8(0xEE, pct);  // untouched
}

void test_arm_parse_valid_values() {
  assertParses("0", 0);
  assertParses("7", 7);
  assertParses("42", 42);
  assertParses("100", 100);
  assertParses("007", 7);
}

void test_arm_parse_clamps_above_100() {
  assertParses("101", 100);
  assertParses("999", 100);
}

void test_arm_parse_rejects_bad_input() {
  assertRejects(nullptr);
  assertRejects("");
  assertRejects("-1");
  assertRejects("+5");
  assertRejects("4a");
  assertRejects(" 4");
  assertRejects("50 ");
  assertRejects("1000");  // more than 3 digits
  assertRejects("4.5");
}

void test_arm_pulse_open_below_close() {
  // Both utility arms: open pulse smaller than close pulse.
  TEST_ASSERT_EQUAL_UINT16(1780, ArmTrigger::pulseFor(0, 1780, 650));
  TEST_ASSERT_EQUAL_UINT16(1215, ArmTrigger::pulseFor(50, 1780, 650));
  TEST_ASSERT_EQUAL_UINT16(650, ArmTrigger::pulseFor(100, 1780, 650));
  TEST_ASSERT_EQUAL_UINT16(1800, ArmTrigger::pulseFor(0, 1800, 750));
  TEST_ASSERT_EQUAL_UINT16(1275, ArmTrigger::pulseFor(50, 1800, 750));
  TEST_ASSERT_EQUAL_UINT16(750, ArmTrigger::pulseFor(100, 1800, 750));
}

void test_arm_pulse_open_above_close() {
  TEST_ASSERT_EQUAL_UINT16(1000, ArmTrigger::pulseFor(0, 1000, 2000));
  TEST_ASSERT_EQUAL_UINT16(1250, ArmTrigger::pulseFor(25, 1000, 2000));
  TEST_ASSERT_EQUAL_UINT16(2000, ArmTrigger::pulseFor(100, 1000, 2000));
}

void test_arm_pulse_clamps_percent() {
  TEST_ASSERT_EQUAL_UINT16(650, ArmTrigger::pulseFor(200, 1780, 650));
}

// The trigger moves at the TOPARM/BOTARM/UARMS speed: the Maestro's fixed rate
// makes a full sweep take as long as a normal arm open, and time shrink with
// the step.
void test_arm_move_time_scales_with_distance() {
  const uint16_t closed = kTopArm.closePulse, open = kTopArm.openPulse;
  const uint32_t full = maestroMoveMs(closed, open, kArmSpeed);
  TEST_ASSERT_EQUAL_UINT32(452, full);  // 1130 us at 25 us/s per unit
  TEST_ASSERT_EQUAL_UINT32(full, maestroMoveMs(open, closed, kArmSpeed));  // either way
  const uint16_t p25 = ArmTrigger::pulseFor(25, closed, open);
  const uint16_t p75 = ArmTrigger::pulseFor(75, closed, open);
  TEST_ASSERT_EQUAL_UINT32(226, maestroMoveMs(p25, p75, kArmSpeed));  // half the travel
  const uint16_t p50 = ArmTrigger::pulseFor(50, closed, open);
  const uint16_t p52 = ArmTrigger::pulseFor(52, closed, open);
  TEST_ASSERT_LESS_OR_EQUAL_UINT32(10, maestroMoveMs(p50, p52, kArmSpeed));  // small step: quick
  TEST_ASSERT_EQUAL_UINT32(0, maestroMoveMs(p50, p50, kArmSpeed));
}

void test_maestro_move_time_speed_zero_is_unlimited() {
  TEST_ASSERT_EQUAL_UINT32(0, maestroMoveMs(650, 1780, 0));
}

void test_arm_trigger_nothing_pending_by_default() {
  ArmTrigger t;
  uint8_t pct = 0xEE;
  TEST_ASSERT_FALSE(t.pending());
  TEST_ASSERT_EQUAL_UINT8(0, t.applied());
  TEST_ASSERT_FALSE(t.takeUpdate(pct));
  TEST_ASSERT_EQUAL_UINT8(0xEE, pct);
}

void test_arm_trigger_hands_out_value_once() {
  ArmTrigger t;
  uint8_t pct = 0;
  t.set(40);
  TEST_ASSERT_TRUE(t.pending());
  TEST_ASSERT_TRUE(t.takeUpdate(pct));
  TEST_ASSERT_EQUAL_UINT8(40, pct);
  TEST_ASSERT_EQUAL_UINT8(40, t.applied());
  TEST_ASSERT_TRUE(t.applied() > 0);
  TEST_ASSERT_FALSE(t.pending());
  TEST_ASSERT_FALSE(t.takeUpdate(pct));
}

void test_arm_trigger_newest_value_wins() {
  ArmTrigger t;
  uint8_t pct = 0;
  t.set(10);
  t.set(60);
  t.set(35);
  TEST_ASSERT_TRUE(t.takeUpdate(pct));
  TEST_ASSERT_EQUAL_UINT8(35, pct);
}

void test_arm_trigger_zero_is_applied_like_any_value() {
  ArmTrigger t;
  uint8_t pct = 0;
  t.set(80);
  t.takeUpdate(pct);
  t.set(0);
  TEST_ASSERT_EQUAL_UINT8(80, t.applied());  // not applied yet
  t.takeUpdate(pct);
  TEST_ASSERT_EQUAL_UINT8(0, t.applied());
  TEST_ASSERT_EQUAL_UINT8(0, t.applied());
}

void test_arm_trigger_cancel_drops_pending() {
  ArmTrigger t;
  uint8_t pct = 0;
  t.set(80);
  t.takeUpdate(pct);
  t.set(90);
  t.cancel();
  TEST_ASSERT_FALSE(t.pending());
  TEST_ASSERT_EQUAL_UINT8(0, t.applied());
  TEST_ASSERT_EQUAL_UINT8(0, t.applied());
  TEST_ASSERT_FALSE(t.takeUpdate(pct));

  t.set(25);  // the next value takes over again
  TEST_ASSERT_TRUE(t.takeUpdate(pct));
  TEST_ASSERT_EQUAL_UINT8(25, pct);
}

void test_arm_trigger_set_clamps_above_100() {
  ArmTrigger t;
  uint8_t pct = 0;
  t.set(250);
  t.takeUpdate(pct);
  TEST_ASSERT_EQUAL_UINT8(100, pct);
}

void test_arm_trigger_command_names() {
  TEST_ASSERT_TRUE(ArmTriggers::isCommand("TOPARMPCT0"));
  TEST_ASSERT_TRUE(ArmTriggers::isCommand("BOTARMPCT55"));
  TEST_ASSERT_TRUE(ArmTriggers::isCommand("UARMSPCT100"));
  TEST_ASSERT_TRUE(ArmTriggers::isCommand("UARMSPCT999"));  // clamps
  // Malformed: ignored, never a known command.
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("TOPARMPCT"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("TOPARMPCT1000"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("TOPARMPCT-5"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("BOTARMPCT 5"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("UARMSPCT50X"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("toparmpct50"));
  // The existing toggles are not trigger commands, and vice versa.
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("TOPARM"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("BOTARM"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("UARMS"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("TOPARMP50"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand("UARMS50"));
  TEST_ASSERT_FALSE(ArmTriggers::isCommand(nullptr));

  TEST_ASSERT_TRUE(classifyLine("BD:TOPARMPCT50", fakeKnownBd) == LineAction::Preempt);
  TEST_ASSERT_TRUE(classifyLine("BD:UARMSPCT", fakeKnownBd) == LineAction::Ignore);
  TEST_ASSERT_TRUE(classifyLine("BD:BOTARMPCT1000", fakeKnownBd) == LineAction::Ignore);
}

static uint8_t takeOrFF(ArmTrigger& t) {
  uint8_t pct = 0xFF;
  t.takeUpdate(pct);
  return pct;
}

void test_arm_triggers_uarms_sets_both() {
  ArmTriggers arms(kTopArm, kBottomArm, kArmSpeed);
  TEST_ASSERT_TRUE(arms.handle("UARMSPCT60"));
  TEST_ASSERT_EQUAL_UINT8(60, takeOrFF(arms.top));
  TEST_ASSERT_EQUAL_UINT8(60, takeOrFF(arms.bottom));
}

void test_arm_triggers_top_and_bottom_independent() {
  ArmTriggers arms(kTopArm, kBottomArm, kArmSpeed);
  TEST_ASSERT_TRUE(arms.handle("TOPARMPCT30"));
  TEST_ASSERT_FALSE(arms.bottom.pending());
  TEST_ASSERT_TRUE(arms.handle("BOTARMPCT70"));
  TEST_ASSERT_EQUAL_UINT8(30, takeOrFF(arms.top));
  TEST_ASSERT_EQUAL_UINT8(70, takeOrFF(arms.bottom));
}

void test_arm_triggers_newest_command_wins_per_arm() {
  ArmTriggers arms(kTopArm, kBottomArm, kArmSpeed);
  arms.handle("UARMSPCT80");
  arms.handle("TOPARMPCT20");
  TEST_ASSERT_EQUAL_UINT8(20, takeOrFF(arms.top));
  TEST_ASSERT_EQUAL_UINT8(80, takeOrFF(arms.bottom));

  arms.handle("BOTARMPCT10");
  arms.handle("UARMSPCT45");
  TEST_ASSERT_EQUAL_UINT8(45, takeOrFF(arms.top));
  TEST_ASSERT_EQUAL_UINT8(45, takeOrFF(arms.bottom));
}

void test_arm_triggers_malformed_changes_nothing() {
  ArmTriggers arms(kTopArm, kBottomArm, kArmSpeed);
  TEST_ASSERT_FALSE(arms.handle("UARMSPCT5a"));
  TEST_ASSERT_FALSE(arms.handle("TOPARM"));
  TEST_ASSERT_FALSE(arms.top.pending());
  TEST_ASSERT_FALSE(arms.bottom.pending());
}

void test_arm_triggers_apply_moves_and_sets_flags() {
  ArmTriggers arms(kTopArm, kBottomArm, kArmSpeed);
  FakeOutputs out;
  DoorFlags flags;

  TEST_ASSERT_FALSE(arms.apply(out, flags));  // nothing pending: nothing sent
  TEST_ASSERT_EQUAL(0, out.calls.size());

  arms.handle("TOPARMPCT50");
  TEST_ASSERT_TRUE(arms.apply(out, flags));
  TEST_ASSERT_EQUAL(1, out.calls.size());
  TEST_ASSERT_EQUAL_STRING("servo 5 1215 100", out.calls[0].c_str());
  TEST_ASSERT_TRUE(flags.topArm);
  TEST_ASSERT_FALSE(flags.bottomArm);
  TEST_ASSERT_FALSE(flags.utilityArm);
  TEST_ASSERT_TRUE(arms.top.applied() > 0);
  TEST_ASSERT_EQUAL_UINT8(0, arms.bottom.applied());

  out.calls.clear();
  arms.handle("BOTARMPCT100");
  arms.apply(out, flags);
  TEST_ASSERT_EQUAL(1, out.calls.size());
  TEST_ASSERT_EQUAL_STRING("servo 4 750 100", out.calls[0].c_str());
  TEST_ASSERT_TRUE(flags.bottomArm);
  TEST_ASSERT_TRUE(flags.utilityArm);  // both open: UARMS closes them

  TEST_ASSERT_FALSE(arms.apply(out, flags));  // values only move the arm once
  TEST_ASSERT_EQUAL(1, out.calls.size());
}

void test_arm_triggers_releasing_one_leaves_the_other() {
  ArmTriggers arms(kTopArm, kBottomArm, kArmSpeed);
  FakeOutputs out;
  DoorFlags flags;
  arms.handle("UARMSPCT80");
  arms.apply(out, flags);

  out.calls.clear();
  arms.handle("TOPARMPCT0");
  arms.apply(out, flags);
  TEST_ASSERT_EQUAL(1, out.calls.size());
  TEST_ASSERT_EQUAL_STRING("servo 5 1780 100", out.calls[0].c_str());  // top closed
  TEST_ASSERT_FALSE(flags.topArm);
  TEST_ASSERT_FALSE(flags.utilityArm);
  TEST_ASSERT_TRUE(flags.bottomArm);
  TEST_ASSERT_EQUAL_UINT8(0, arms.top.applied());
  TEST_ASSERT_EQUAL_UINT8(80, arms.bottom.applied());  // bottom untouched
}

void test_arm_triggers_cancel_drops_both() {
  ArmTriggers arms(kTopArm, kBottomArm, kArmSpeed);
  FakeOutputs out;
  DoorFlags flags;
  arms.handle("UARMSPCT80");
  arms.apply(out, flags);
  arms.handle("TOPARMPCT30");  // not applied yet
  arms.cancel();
  TEST_ASSERT_EQUAL_UINT8(0, arms.top.applied());
  TEST_ASSERT_EQUAL_UINT8(0, arms.bottom.applied());
  out.calls.clear();
  TEST_ASSERT_FALSE(arms.apply(out, flags));  // the dropped value never moves the arm
  TEST_ASSERT_EQUAL(0, out.calls.size());
}

// Wires an ArmTriggers to the CommandRunner the way the firmware does
// (doCommand(), stopEverything(), readSerial()): trigger lines only record
// their value, every other command and every cleanup cancels the triggers,
// and the arms move right after each poll.
class TriggerIO : public FakeIO {
 public:
  ArmTriggers arms{kTopArm, kBottomArm, kArmSpeed};
  FakeOutputs out;
  DoorFlags flags;

  void cleanup() override {
    arms.cancel();
    FakeIO::cleanup();
  }
  void dispatch(const char* line) override {
    if (strncmp(line, "BD:", 3) == 0 && arms.handle(line + 3)) {
      log.push_back(std::string("trigger ") + line + " @" + std::to_string(t));
      return;
    }
    arms.cancel();
    FakeIO::dispatch(line);
  }
  void runUntil(unsigned long until) {
    while (t < until) {
      runner.poll();
      arms.apply(out, flags);
      t++;
    }
  }
};

// An idle body: a 20 Hz stream only moves the arm. No cleanup, nothing else.
void test_arm_trigger_on_idle_body_only_moves_arm() {
  TriggerIO io;
  io.send(0, "BD:TOPARMPCT10\r");
  io.send(50, "BD:TOPARMPCT20\r");
  io.send(100, "BD:TOPARMPCT30\r");
  io.runUntil(200);
  assertLog({"trigger BD:TOPARMPCT10 @0", "trigger BD:TOPARMPCT20 @50",
             "trigger BD:TOPARMPCT30 @100"}, io);
  TEST_ASSERT_EQUAL(3, io.out.calls.size());
  TEST_ASSERT_EQUAL_STRING("servo 5 1667 100", io.out.calls[0].c_str());  // acted on at once
  TEST_ASSERT_EQUAL_STRING("servo 5 1441 100", io.out.calls[2].c_str());
}

// Lines already waiting together are coalesced: only the newest value moves the arm.
void test_arm_trigger_backlog_moves_to_newest_only() {
  TriggerIO io;
  io.send(0, "BD:UARMSPCT10\rBD:UARMSPCT20\rBD:UARMSPCT90\r");
  io.runUntil(5);
  TEST_ASSERT_EQUAL(2, io.out.calls.size());
  TEST_ASSERT_EQUAL_STRING("servo 5 763 100", io.out.calls[0].c_str());
  TEST_ASSERT_EQUAL_STRING("servo 4 855 100", io.out.calls[1].c_str());
}

// A running sequence is interrupted and cleaned up, then the arm moves.
void test_arm_trigger_interrupts_running_sequence() {
  TriggerIO io;
  io.send(0, "BD:CANTINA\r");
  io.send(100, "BD:BOTARMPCT50\r");
  io.send(150, "BD:BOTARMPCT60\r");
  io.runUntil(200);
  assertLog({"run BD:CANTINA @0", "cleanup", "trigger BD:BOTARMPCT50 @100",
             "trigger BD:BOTARMPCT60 @150"}, io);  // cleanup once, not per value
  TEST_ASSERT_EQUAL(2, io.out.calls.size());
  TEST_ASSERT_EQUAL_STRING("servo 4 1275 100", io.out.calls[0].c_str());
}

void test_arm_trigger_malformed_does_not_interrupt() {
  TriggerIO io;
  io.send(0, "BD:SHORT\r");
  io.send(10, "BD:TOPARMPCT1000\r");
  io.send(20, "BD:UARMSPCT\r");
  io.runUntil(100);
  assertLog({"run BD:SHORT @0", "done BD:SHORT"}, io);
  TEST_ASSERT_EQUAL(0, io.out.calls.size());
}

// Another command takes the arms back: its value is dropped, and the next trigger value takes over again.
void test_other_command_takes_arms_back() {
  TriggerIO io;
  io.send(0, "BD:UARMSPCT70\r");
  io.runUntil(10);
  TEST_ASSERT_TRUE(io.arms.top.applied() > 0);

  io.send(10, "BD:SHORT\r");
  io.runUntil(20);
  TEST_ASSERT_EQUAL_UINT8(0, io.arms.top.applied());
  TEST_ASSERT_EQUAL_UINT8(0, io.arms.bottom.applied());

  io.out.calls.clear();
  io.send(100, "BD:TOPARMPCT40\r");
  io.runUntil(110);
  TEST_ASSERT_EQUAL(1, io.out.calls.size());
  TEST_ASSERT_TRUE(io.arms.top.applied() > 0);
}

void test_stop_takes_arms_back() {
  TriggerIO io;
  io.send(0, "BD:TOPARMPCT70\r");
  io.send(10, "BD:STOP\r");
  io.runUntil(20);
  assertLog({"trigger BD:TOPARMPCT70 @0", "cleanup"}, io);
  TEST_ASSERT_EQUAL_UINT8(0, io.arms.top.applied());
}

// ── Servo release ────────────────────────────────────────────────────────────

void test_release_due_after_move_and_margin() {
  ServoReleaseTimer r;
  TEST_ASSERT_FALSE(r.takeDue(0));        // never moved: nothing to release
  r.moved(1000, 452, 300);
  TEST_ASSERT_FALSE(r.takeDue(1751));
  TEST_ASSERT_TRUE(r.takeDue(1752));
  TEST_ASSERT_FALSE(r.takeDue(5000));     // once only
  TEST_ASSERT_FALSE(r.engaged());
}

// A trigger held still at any value, 100 included, is released; the next
// value re-engages the arm and restarts its timer.
void test_release_after_trigger_stops_changing() {
  ServoReleaseTimer r;
  uint32_t t = 0;
  for (int i = 0; i < 10; i++, t += 50) {  // 20 Hz stream: never released
    r.moved(t, 9, 300);
    TEST_ASSERT_FALSE(r.takeDue(t + 49));
  }
  // Last value (say 100%) at t - 50; quiet from then on.
  TEST_ASSERT_TRUE(r.takeDue(t - 50 + 309));
  r.moved(t + 1000, 9, 300);              // the next value
  TEST_ASSERT_TRUE(r.engaged());
  TEST_ASSERT_FALSE(r.takeDue(t + 1308));
  TEST_ASSERT_TRUE(r.takeDue(t + 1309));
}

// Each arm keeps its own timer: a quiet one is released while the other
// is still moving, and the moving one isn't cut mid-move.
void test_release_timers_are_independent() {
  ServoReleaseTimer top, bottom;
  top.moved(0, 9, 300);
  bottom.moved(0, 9, 300);
  bottom.moved(200, 452, 300);  // bottom keeps moving
  TEST_ASSERT_TRUE(top.takeDue(309));
  TEST_ASSERT_FALSE(bottom.takeDue(309));
  TEST_ASSERT_FALSE(bottom.takeDue(951));
  TEST_ASSERT_TRUE(bottom.takeDue(952));
}

void test_release_survives_millis_wrap() {
  ServoReleaseTimer r;
  r.moved(0xFFFFFF00UL, 452, 300);  // due after the wrap
  TEST_ASSERT_FALSE(r.takeDue(0xFFFFFFF0UL));
  TEST_ASSERT_FALSE(r.takeDue(0x00000100UL));
  TEST_ASSERT_TRUE(r.takeDue(0x00000300UL));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_reader_returns_line_on_cr_or_lf);
  RUN_TEST(test_reader_skips_empty_lines);
  RUN_TEST(test_reader_holds_longest_bd_command);
  RUN_TEST(test_reader_drops_overlong_line_whole);
  RUN_TEST(test_classify);
  RUN_TEST(test_idle_command_runs_to_completion);
  RUN_TEST(test_new_command_interrupts_sequence_immediately);
  RUN_TEST(test_stop_interrupts_and_is_only_cleanup);
  RUN_TEST(test_stop_when_idle_still_cleans_up);
  RUN_TEST(test_estop_mid_sequence_does_not_clean_up);
  RUN_TEST(test_inline_lines_run_without_interrupting);
  RUN_TEST(test_unknown_and_dome_lines_are_ignored_mid_sequence);
  RUN_TEST(test_marcduino_interrupts_sequence);
  RUN_TEST(test_line_split_across_sequence_end_arrives_whole);
  RUN_TEST(test_line_split_across_sequence_start_arrives_whole);
  RUN_TEST(test_wait_returns_false_until_interruption_handled);
  RUN_TEST(test_move_all_panels_sets_flags_with_targets);
  RUN_TEST(test_abort_cleanup_resets_everything);
  RUN_TEST(test_abort_cleanup_homes_periscope_only_while_routine_running);
  RUN_TEST(test_periscope_tracker_survives_millis_wrap);
  RUN_TEST(test_arm_parse_valid_values);
  RUN_TEST(test_arm_parse_clamps_above_100);
  RUN_TEST(test_arm_parse_rejects_bad_input);
  RUN_TEST(test_arm_pulse_open_below_close);
  RUN_TEST(test_arm_pulse_open_above_close);
  RUN_TEST(test_arm_pulse_clamps_percent);
  RUN_TEST(test_arm_move_time_scales_with_distance);
  RUN_TEST(test_maestro_move_time_speed_zero_is_unlimited);
  RUN_TEST(test_arm_trigger_nothing_pending_by_default);
  RUN_TEST(test_arm_trigger_hands_out_value_once);
  RUN_TEST(test_arm_trigger_newest_value_wins);
  RUN_TEST(test_arm_trigger_zero_is_applied_like_any_value);
  RUN_TEST(test_arm_trigger_cancel_drops_pending);
  RUN_TEST(test_arm_trigger_set_clamps_above_100);
  RUN_TEST(test_arm_trigger_command_names);
  RUN_TEST(test_arm_triggers_uarms_sets_both);
  RUN_TEST(test_arm_triggers_top_and_bottom_independent);
  RUN_TEST(test_arm_triggers_newest_command_wins_per_arm);
  RUN_TEST(test_arm_triggers_malformed_changes_nothing);
  RUN_TEST(test_arm_triggers_apply_moves_and_sets_flags);
  RUN_TEST(test_arm_triggers_releasing_one_leaves_the_other);
  RUN_TEST(test_arm_triggers_cancel_drops_both);
  RUN_TEST(test_arm_trigger_on_idle_body_only_moves_arm);
  RUN_TEST(test_arm_trigger_backlog_moves_to_newest_only);
  RUN_TEST(test_arm_trigger_interrupts_running_sequence);
  RUN_TEST(test_arm_trigger_malformed_does_not_interrupt);
  RUN_TEST(test_other_command_takes_arms_back);
  RUN_TEST(test_stop_takes_arms_back);
  RUN_TEST(test_release_due_after_move_and_margin);
  RUN_TEST(test_release_after_trigger_stops_changing);
  RUN_TEST(test_release_timers_are_independent);
  RUN_TEST(test_release_survives_millis_wrap);
  return UNITY_END();
}
