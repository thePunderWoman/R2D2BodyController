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
inline uint32_t maestroMoveMs(uint16_t fromPulse, uint16_t toPulse, uint16_t speed) {
  if (speed == 0) return 0;
  const uint32_t distance =
      fromPulse > toPulse ? (uint32_t)(fromPulse - toPulse) : (uint32_t)(toPulse - fromPulse);
  return distance * 40UL / speed;
}
