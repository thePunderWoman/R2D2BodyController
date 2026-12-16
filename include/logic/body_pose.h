// body_pose.h — door/arm state, the all-panels moves and the cleanup run
// when a sequence is interrupted or BD:STOP arrives. Hardware-free (no
// Arduino); the firmware supplies the servos, lights and sound through
// BodyOutputs and the positions from config.h.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Which doors and arms the firmware believes are open. The toggles in
// doors.cpp read these to decide whether to open or close.
struct DoorFlags {
  bool utilityArm = false;
  bool topArm = false;
  bool bottomArm = false;
  bool left = false;
  bool right = false;
  bool cbi = false;
  bool data = false;
  bool doors = false;
  bool cbiData = false;

  void setAll(bool open);
  // Recomputes the group flags from the panels': doors when all four doors are
  // open, cbiData when CBI and data are, utilityArm when both arms are.
  void syncGroups();
};

struct ServoTarget {
  uint8_t channel;
  uint16_t pos;
  uint16_t speed;
};

class BodyOutputs {
 public:
  virtual ~BodyOutputs() {}
  virtual void moveServo(uint8_t channel, uint16_t pos, uint16_t speed) = 0;
  virtual void panelLight(const char* cmd) = 0;  // RGB-DPL
  virtual void busCommand(const char* cmd) = 0;  // WCB trunk (periscope)
  virtual void stopSound() = 0;                  // stop the WAV, muse back on
  virtual void statusLed(bool on) = 0;
};

// Sends every door and arm to its target, sets all the flags to match, then
// turns the panel lights on (open) or off (closed). Flags change together
// with the targets, before the caller waits for the servos, so an
// interrupted wait can't leave them disagreeing with the servos.
void moveAllPanels(BodyOutputs& out, DoorFlags& flags,
                   const ServoTarget* targets, size_t count, bool open);

// One door or arm as a panel: its channel, its open flag in DoorFlags, the
// panel lights its BD: command switches (nullptr for none), and the Maestro
// speeds that command opens and closes it at.
struct PanelSpec {
  uint8_t channel;
  bool DoorFlags::*flag;
  const char* lightOn;
  const char* lightOff;
  uint16_t openSpeed;
  uint16_t closeSpeed;
};

// Opens or closes one panel the way its BD: command does: switches its
// lights, moves the servo to pos at speed, sets its flag and keeps the group
// flags in step. Doesn't wait, so it suits CAPI MOVE (0 % and 100 %).
void movePanel(BodyOutputs& out, DoorFlags& flags, const PanelSpec& panel, bool open,
               uint16_t pos, uint16_t speed);

// Tracks a periscope routine the body started (VADER, DISCO, ALARM), so
// cleanup homes the periscope only while that routine may still be running.
// ":PH" raises the periscope before homing it, so sending it when the
// periscope is already down would bounce it up and back down.
class PeriscopeTracker {
 public:
  void started(unsigned long now, unsigned long busyMs);
  // True if a routine may still be running; forgets it either way.
  bool takeNeedsHome(unsigned long now);

 private:
  bool active_ = false;
  unsigned long start_ = 0;
  unsigned long busyMs_ = 0;
};

// The panel-light commands that put RGB-DPL back to its normal look, sent
// before the closing ALLOFF. They undo what the sequences change: Cantina's
// SCHEME, Scream's PERSONALITY, Overload's and Heart's CBIMODE.
extern const char* const kDefaultLightCommands[];
extern const size_t kDefaultLightCommandCount;

// Periscope home command (raise, rotate to 0°, lower, light kit off).
extern const char* const kPeriscopeHome;

// Abort cleanup, run when a sequence is interrupted and on every BD:STOP:
// restore the default lights, send every door and arm to rest without
// waiting (a following command that moves the same servos just retargets
// them), stop the sound, turn the status LED off, and home the periscope if
// a body routine may still have it up.
void abortCleanup(BodyOutputs& out, DoorFlags& flags,
                  const ServoTarget* rest, size_t restCount,
                  PeriscopeTracker& periscope, unsigned long now);
