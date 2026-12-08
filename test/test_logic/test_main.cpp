// Native tests for the hardware-free logic in src/logic/.
#include <unity.h>

#include <string.h>

#include <string>
#include <vector>

#include "logic/body_pose.h"
#include "logic/command_runner.h"
#include "logic/line_reader.h"

// ── Fakes ────────────────────────────────────────────────────────────────────

static bool fakeKnownBd(const char* name) {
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
  return UNITY_END();
}
