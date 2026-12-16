// servo_settings.h — each servo's calibration: its closed and open ends, its
// default speed, acceleration, label and group. Hardware-free (no Arduino), so
// it is compiled and tested natively.
//
// The ends are also the travel limits: no move goes past them. Every door and
// arm command reads its positions from here, so a calibration changed over
// CAPI (SET, then SAVE) applies to the BD: commands and the sequences too. The
// values in config.h are only the firmware defaults that RESET restores.
#pragma once

#include <stddef.h>
#include <stdint.h>

// A pulse width pct percent (0-100) of the way from closedUs (0 %) to openUs
// (100 %). Works whichever of the two is larger. Above 100 counts as 100.
uint16_t percentToPulse(uint8_t pct, uint16_t closedUs, uint16_t openUs);

// The Maestro Set Speed (0.25 us per 10 ms) that takes travelMs to go from
// one end to the other. 0 (no limit on the Maestro) when travelMs is 0 or the
// ends are equal; otherwise at least 1 and at most kMaxMaestroSpeed.
uint16_t maestroSpeedFor(uint16_t closedUs, uint16_t openUs, uint16_t travelMs);
const uint16_t kMaxMaestroSpeed = 16383;

// The full-range travel time, in ms, of a move at Maestro speed. The inverse
// of maestroSpeedFor(), used for the default speed_ms of each servo.
uint16_t travelMsFor(uint16_t closedUs, uint16_t openUs, uint16_t maestroSpeed);

// The lowest and highest end a SET may give. Wide enough for any hobby servo,
// and keeps a mistyped value (0, or 20000) from slamming a servo into a stop.
const uint16_t kMinEndUs = 400;
const uint16_t kMaxEndUs = 2600;

struct ServoSettings {
  static const size_t kLabelSize = 24 + 1;  // CAPI label limit, plus NUL
  static const size_t kGroupSize = 28 + 1;  // CAPI group limit, plus NUL

  uint16_t closedUs;
  uint16_t openUs;
  uint16_t speedMs;  // a full closed-to-open move; 0 = as fast as possible
  bool hasAccel;     // false: leave the Maestro's own acceleration setting
  uint8_t accel;     // Maestro scale: 0 unlimited, 1 gentlest to 255 steepest
  char label[kLabelSize];
  char group[kGroupSize];
};

class ServoTable {
 public:
  static const uint8_t kMaxServos = 8;
  static const uint8_t kAll = 255;  // reset() every servo

  // Copies the defaults (at most kMaxServos) and starts from them.
  ServoTable(const ServoSettings* defaults, uint8_t count);

  uint8_t count() const { return count_; }
  const ServoSettings& operator[](uint8_t i) const { return live_[i]; }
  ServoSettings& live(uint8_t i) { return live_[i]; }

  uint16_t closedUs(uint8_t i) const { return live_[i].closedUs; }
  uint16_t openUs(uint8_t i) const { return live_[i].openUs; }
  uint16_t percentUs(uint8_t i, uint8_t pct) const;
  // us pulled inside the servo's two ends.
  uint16_t clamp(uint8_t i, uint16_t us) const;
  // The Maestro speed for the servo's speed_ms, or for travelMs instead.
  uint16_t maestroSpeed(uint8_t i) const;
  uint16_t maestroSpeed(uint8_t i, uint16_t travelMs) const;

  // Back to the firmware defaults: servo i, or kAll.
  void reset(uint8_t i);

  // Storage. save() writes the live settings into out and returns the size,
  // or 0 if out is too small. load() takes them back; it returns false, and
  // changes nothing, for a blob it can't trust (another layout or servo
  // count, an end outside kMinEndUs..kMaxEndUs, an unterminated string).
  static const size_t kBlobHeader = 4;
  static const size_t kBlobPerServo = 8 + ServoSettings::kLabelSize + ServoSettings::kGroupSize;
  static const size_t kMaxBlobSize = kBlobHeader + kMaxServos * kBlobPerServo;
  size_t save(uint8_t* out, size_t size) const;
  bool load(const uint8_t* in, size_t size);

 private:
  ServoSettings defaults_[kMaxServos];
  ServoSettings live_[kMaxServos];
  uint8_t count_;
};
