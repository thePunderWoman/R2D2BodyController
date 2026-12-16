// estop.h — E S T O P: emergency stop, and the blocking-delay primitive that
// watches for it.
#pragma once

#include <Arduino.h>

// ESP32 has no AVR-style "jump to address 0" reset vector; ESP.restart()
// triggers a real chip reset, which re-runs setup() the same way — and
// setup() always calls resetServos(). Used by performEStop() as the only
// way out of its RESET wait, so ESTOP never has to unwind back into
// whatever sequence it interrupted.
void softReset();

// Releases every servo (goes limp/unpowered, no fighting the Maestro to hold
// a position) and then blocks forever — no other command, sequence, or panel
// update runs again. The only way out is "BD:RESET", which reboots the board
// (see softReset above) rather than trying to resume whatever was
// interrupted. Never returns. While it waits, CAPI keeps answering (see
// estopLatched()).
void performEStop();

// True once ESTOP has latched, until the reboot: CAPI MOVE and HOME are
// refused with "stopped".
bool estopLatched();

// Blocking delay used throughout the sequences. While it waits it reads the
// serial line (through the one CommandRunner): BD:ESTOP stops at once, CB/DP
// and BD:WIFI run in place, and any other known command interrupts. Returns
// true when the full duration has passed, or false as soon as a command
// interrupts; the caller must then return without moving anything else.
// Releases idle servos while it waits, since sequences spend most of their
// time in here rather than in loop().
bool waitTime(unsigned long duration);
