#include "logic/body_pose.h"

void DoorFlags::setAll(bool open) {
  utilityArm = topArm = bottomArm = open;
  left = right = cbi = data = open;
  doors = cbiData = open;
}

void DoorFlags::syncGroups() {
  doors = left && right && cbi && data;
  cbiData = cbi && data;
  utilityArm = topArm && bottomArm;
}

void movePanel(BodyOutputs& out, DoorFlags& flags, const PanelSpec& panel, bool open,
               uint16_t pos, uint16_t speed) {
  const char* light = open ? panel.lightOn : panel.lightOff;
  if (light != nullptr) out.panelLight(light);
  out.moveServo(panel.channel, pos, speed);
  flags.*panel.flag = open;
  flags.syncGroups();
}

void moveAllPanels(BodyOutputs& out, DoorFlags& flags,
                   const ServoTarget* targets, size_t count, bool open) {
  for (size_t i = 0; i < count; i++) {
    out.moveServo(targets[i].channel, targets[i].pos, targets[i].speed);
  }
  flags.setAll(open);
  out.panelLight(open ? "ALLON" : "ALLOFF");
}

void PeriscopeTracker::started(unsigned long now, unsigned long busyMs) {
  active_ = true;
  start_ = now;
  busyMs_ = busyMs;
}

bool PeriscopeTracker::takeNeedsHome(unsigned long now) {
  // 32-bit like millis() on the ESP32, so the subtraction survives its wrap.
  const bool needed = active_ && (uint32_t)(now - start_) < busyMs_;
  active_ = false;
  return needed;
}

const char* const kDefaultLightCommands[] = {
  "SCHEME CLASSIC",
  "PERSONALITY NORMAL",
  "CBIMODE 0",
};
const size_t kDefaultLightCommandCount =
    sizeof(kDefaultLightCommands) / sizeof(kDefaultLightCommands[0]);

const char* const kPeriscopeHome = ":PH";

void abortCleanup(BodyOutputs& out, DoorFlags& flags,
                  const ServoTarget* rest, size_t restCount,
                  PeriscopeTracker& periscope, unsigned long now) {
  for (size_t i = 0; i < kDefaultLightCommandCount; i++) {
    out.panelLight(kDefaultLightCommands[i]);
  }
  moveAllPanels(out, flags, rest, restCount, false);
  out.stopSound();
  out.statusLed(false);
  if (periscope.takeNeedsHome(now)) out.busCommand(kPeriscopeHome);
}
