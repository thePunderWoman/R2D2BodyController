// arm_trigger.h — direct, analog control of the utility arms
// (BD:TOPARMPCT<n>, BD:BOTARMPCT<n>, BD:UARMSPCT<n>, n = 0-100 percent open).
// Hardware-free (no Arduino), so it is compiled and tested natively.
//
// Not a sequence: a controller's analog trigger streams a percentage at about
// 20 Hz, and the arm follows it. The command records the newest value; the
// firmware moves the arm with ArmTriggers::apply() right after reading serial.
// Commands only ever reach the dispatcher once no sequence is running (the
// CommandRunner interrupts a running one and cleans up first), and on an idle
// body they are dispatched with no cleanup at all, so a stream of values only
// moves the arm.
//
// Any other BD: command, :OP/:CL/:SE, STOP or RESET calls cancel(): it takes
// the arms back, and the next trigger value takes over again. ESTOP never
// returns (only a reboot gets out of it), so no trigger can move an arm after it.
#pragma once

#include <stdint.h>

#include "logic/body_pose.h"
#include "logic/servo_settings.h"

// One arm's trigger state.
class ArmTrigger {
 public:
  // Parses the number after BD:TOPARMPCT and friends: 1 to 3 decimal digits
  // and nothing else. Values above 100 clamp to 100. Returns false (pct
  // untouched) on bad input.
  static bool parsePercent(const char* s, uint8_t& pct);

  // Pulse width pct percent of the way from closePulse (0%) to openPulse
  // (100%). Works whichever of the two is larger (both arms open below close).
  static uint16_t pulseFor(uint8_t pct, uint16_t closePulse, uint16_t openPulse);

  // Records the newest trigger position. Only the latest value is kept.
  void set(uint8_t pct);

  // Something else takes the arm back. Drops any value not applied yet; the
  // arm is no longer held.
  void cancel();

  // True when set() has a value that takeUpdate() has not handed out yet.
  bool pending() const { return dirty_; }

  // True while the trigger holds the arm open (last applied value above 0).
  // The arm's servo must not be released while this is true.
  bool held() const { return applied_ > 0; }

  // The last value takeUpdate() handed out (0 after cancel()).
  uint8_t applied() const { return applied_; }

  // Hands out the newest value, if there is one, and marks it applied.
  bool takeUpdate(uint8_t& pct);

 private:
  uint8_t target_ = 0;
  bool dirty_ = false;
  uint8_t applied_ = 0;
};

// One utility arm's servo: its Maestro channel and its closed (0%) and open
// (100%) pulses.
struct ArmServo {
  uint8_t channel;
  uint16_t closePulse;
  uint16_t openPulse;
};

// Both arms' triggers. TOPARMPCT and BOTARMPCT set one arm each; UARMSPCT sets
// both to the same value. There is no third state: the newest command for an
// arm wins, whichever of the three it came from.
class ArmTriggers {
 public:
  // speed: Maestro Set Speed units for every trigger move. The Maestro moves
  // at a fixed rate, so move time already scales with distance: a full 0->100
  // sweep takes as long as a normal arm open at the same speed, and a small
  // step is over in a few milliseconds. Must not be 0 (0 = no speed limit).
  ArmTriggers(ArmServo top, ArmServo bottom, uint8_t speed)
      : top_(top), bottom_(bottom), speed_(speed) {}

  // True if name (BD: prefix stripped) is a well-formed trigger command, e.g.
  // "TOPARMPCT50". Malformed ones ("TOPARMPCT", "UARMSPCT-1") are false.
  static bool isCommand(const char* name);

  // Records a well-formed trigger command. Returns false, changing nothing,
  // for anything else.
  bool handle(const char* name);

  // The arms' ends changed (a CAPI SET or RESET): use these from now on.
  void setServos(ArmServo top, ArmServo bottom) {
    top_ = top;
    bottom_ = bottom;
  }

  // Another command takes both arms back.
  void cancel();

  // Moves each arm that has a new value to it and keeps the open flags in
  // step: an arm is open while its value is above 0, and utilityArm is set
  // when both are, the way UtilityArms() reads it. Returns true if it moved
  // anything.
  bool apply(BodyOutputs& out, DoorFlags& flags);

  ArmTrigger top;
  ArmTrigger bottom;

 private:
  bool applyOne(ArmTrigger& trigger, const ArmServo& servo, BodyOutputs& out, bool& openFlag);

  ArmServo top_;
  ArmServo bottom_;
  uint8_t speed_;
};
