#include "logic/arm_trigger.h"

#include <string.h>

bool ArmTrigger::parsePercent(const char* s, uint8_t& pct) {
  if (s == nullptr) return false;
  unsigned value = 0;
  unsigned digits = 0;
  for (; *s != '\0'; s++, digits++) {
    if (*s < '0' || *s > '9' || digits == 3) return false;
    value = value * 10 + (unsigned)(*s - '0');
  }
  if (digits == 0) return false;
  pct = (uint8_t)(value > 100 ? 100 : value);
  return true;
}

uint16_t ArmTrigger::pulseFor(uint8_t pct, uint16_t closePulse, uint16_t openPulse) {
  if (pct > 100) pct = 100;
  const int32_t range = (int32_t)openPulse - (int32_t)closePulse;
  return (uint16_t)((int32_t)closePulse + range * pct / 100);
}

void ArmTrigger::set(uint8_t pct) {
  target_ = pct > 100 ? 100 : pct;
  dirty_ = true;
}

void ArmTrigger::cancel() {
  dirty_ = false;
  applied_ = 0;
}

bool ArmTrigger::takeUpdate(uint8_t& pct) {
  if (!dirty_) return false;
  dirty_ = false;
  pct = target_;
  applied_ = pct;
  return true;
}

// Which arms a trigger command names, and its percentage. Returns false for
// anything that isn't a well-formed trigger command.
static bool parseCommand(const char* name, bool& top, bool& bottom, uint8_t& pct) {
  static const struct {
    const char* prefix;
    bool top;
    bool bottom;
  } kCommands[] = {
    {"TOPARMPCT", true, false},
    {"BOTARMPCT", false, true},
    {"UARMSPCT", true, true},
  };
  if (name == nullptr) return false;
  for (const auto& c : kCommands) {
    const size_t len = strlen(c.prefix);
    if (strncmp(name, c.prefix, len) == 0) {
      if (!ArmTrigger::parsePercent(name + len, pct)) return false;
      top = c.top;
      bottom = c.bottom;
      return true;
    }
  }
  return false;
}

bool ArmTriggers::isCommand(const char* name) {
  bool top, bottom;
  uint8_t pct;
  return parseCommand(name, top, bottom, pct);
}

bool ArmTriggers::handle(const char* name) {
  bool setTop, setBottom;
  uint8_t pct;
  if (!parseCommand(name, setTop, setBottom, pct)) return false;
  if (setTop) top.set(pct);
  if (setBottom) bottom.set(pct);
  return true;
}

void ArmTriggers::cancel() {
  top.cancel();
  bottom.cancel();
}

bool ArmTriggers::applyOne(ArmTrigger& trigger, const ArmServo& servo, BodyOutputs& out,
                           bool& openFlag) {
  uint8_t pct;
  if (!trigger.takeUpdate(pct)) return false;
  out.moveServo(servo.channel, ArmTrigger::pulseFor(pct, servo.closePulse, servo.openPulse),
                speed_);
  openFlag = pct > 0;  // so a following TOPARM/BOTARM/UARMS closes it
  return true;
}

bool ArmTriggers::apply(BodyOutputs& out, DoorFlags& flags) {
  const bool movedTop = applyOne(top, top_, out, flags.topArm);
  const bool movedBottom = applyOne(bottom, bottom_, out, flags.bottomArm);
  if (!movedTop && !movedBottom) return false;
  flags.utilityArm = flags.topArm && flags.bottomArm;
  return true;
}
