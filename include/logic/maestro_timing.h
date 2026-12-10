// maestro_timing.h — how long a Maestro move takes. Hardware-free (no
// Arduino), so it is compiled and tested natively.
//
// Maestro Set Speed is in units of 0.25 us per 10 ms, so a move of d us at
// speed s takes d * 4 / s ticks of 10 ms: d * 40 / s ms. Because the speed is
// a rate, a move's time scales with its distance on its own; the utility-arm
// trigger relies on that (see logic/arm_trigger.h).
#pragma once

#include <stdint.h>

// Milliseconds the Maestro takes to move from one pulse to another at speed.
// Speed 0 means no limit on the Maestro: the servo jumps, so this returns 0.
inline uint32_t maestroMoveMs(uint16_t fromPulse, uint16_t toPulse, uint8_t speed) {
  if (speed == 0) return 0;
  const uint32_t distance =
      fromPulse > toPulse ? (uint32_t)(fromPulse - toPulse) : (uint32_t)(toPulse - fromPulse);
  return distance * 40UL / speed;
}

// When one channel should be released (Set Target 0: no pulse, the servo goes
// limp). Every move re-engages the channel and restarts its timer; once the
// move plus a settle margin has passed with no newer move, the channel is
// due once. Each channel has its own, so a quiet one is released while
// another is still moving. Applies to every move, the utility-arm trigger's
// included: a trigger that has stopped changing leaves its arm unpowered
// until the next value, instead of buzzing while it holds still.
class ServoReleaseTimer {
 public:
  // A move started at now that takes moveMs.
  void moved(uint32_t now, uint32_t moveMs, uint32_t marginMs) {
    releaseAt_ = now + moveMs + marginMs;
    engaged_ = true;
  }

  // True once, when the channel should be released. Survives millis() wrap.
  bool takeDue(uint32_t now) {
    if (!engaged_ || (int32_t)(now - releaseAt_) < 0) return false;
    engaged_ = false;
    return true;
  }

  bool engaged() const { return engaged_; }

 private:
  uint32_t releaseAt_ = 0;
  bool engaged_ = false;
};
