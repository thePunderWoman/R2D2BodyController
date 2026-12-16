// servo_config.h — the live servo calibration (logic/servo_settings.h), with
// the defaults from config.h, kept in NVS. Index = Maestro channel
// (LEFT_DOOR ... TOP_UTIL_ARM).
//
// Every door and arm command reads its positions through closedUs(),
// openUs() and percentUs(), so a calibration changed over CAPI applies to them
// at once.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "logic/servo_settings.h"

extern ServoTable servoTable;

inline uint16_t closedUs(uint8_t channel) { return servoTable.closedUs(channel); }
inline uint16_t openUs(uint8_t channel) { return servoTable.openUs(channel); }
inline uint16_t percentUs(uint8_t channel, uint8_t pct) {
  return servoTable.percentUs(channel, pct);
}

// Loads the saved calibration, if there is one the table accepts; otherwise
// keeps the defaults. Call from setup() before the first move.
void loadServoSettings();

// Writes a blob from ServoTable::save() to NVS. False if it couldn't.
bool storeServoSettings(const uint8_t* blob, size_t size);
