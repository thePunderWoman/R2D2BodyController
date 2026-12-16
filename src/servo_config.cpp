#include "servo_config.h"

#include <Preferences.h>
#include <string.h>

#include "config.h"

static const char* const kNvsNamespace = "body";
static const char* const kNvsKey = "servos";

// speed_ms defaults to the time the BD: open command takes for a full move,
// so a CAPI move at the default speed looks like the body's own.
static ServoSettings servoDefault(uint16_t closedUs, uint16_t openUs, uint16_t maestroSpeed,
                                  const char* label, const char* group) {
  ServoSettings s = {};
  s.closedUs = closedUs;
  s.openUs = openUs;
  s.speedMs = travelMsFor(closedUs, openUs, maestroSpeed);
  s.hasAccel = false;
  s.accel = 0;
  strncpy(s.label, label, sizeof(s.label) - 1);
  strncpy(s.group, group, sizeof(s.group) - 1);
  return s;
}

// In Maestro channel order: LEFT_DOOR (0) ... TOP_UTIL_ARM (5).
static const ServoSettings kDefaults[NBR_SERVOS] = {
  servoDefault(LEFT_DOOR_CLOSE_DEFAULT, LEFT_DOOR_OPEN_DEFAULT, DOOR_OPEN_SPEED,
               "Left door", "Body/Doors"),
  servoDefault(RIGHT_DOOR_CLOSE_DEFAULT, RIGHT_DOOR_OPEN_DEFAULT, DOOR_OPEN_SPEED,
               "Right door", "Body/Doors"),
  servoDefault(CBI_DOOR_CLOSE_DEFAULT, CBI_DOOR_OPEN_DEFAULT, DOOR_OPEN_SPEED,
               "CBI door", "Body/Doors"),
  servoDefault(DATA_DOOR_CLOSE_DEFAULT, DATA_DOOR_OPEN_DEFAULT, DOOR_OPEN_SPEED,
               "Data panel door", "Body/Doors"),
  servoDefault(BOTTOM_ARM_CLOSE_DEFAULT, BOTTOM_ARM_OPEN_DEFAULT, UTILITYARMSSPEED,
               "Bottom utility arm", "Body/Arms"),
  servoDefault(TOP_ARM_CLOSE_DEFAULT, TOP_ARM_OPEN_DEFAULT, UTILITYARMSSPEED,
               "Top utility arm", "Body/Arms"),
};
static_assert(LEFT_DOOR == 0 && RIGHT_DOOR == 1 && CBI_DOOR == 2 && DATA_DOOR == 3 &&
                  BOTTOM_UTIL_ARM == 4 && TOP_UTIL_ARM == 5,
              "kDefaults is in Maestro channel order");

ServoTable servoTable(kDefaults, NBR_SERVOS);

void loadServoSettings() {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) return;  // nothing saved yet
  uint8_t blob[ServoTable::kMaxBlobSize];
  const size_t size = prefs.getBytesLength(kNvsKey);
  if (size > 0 && size <= sizeof(blob) && prefs.getBytes(kNvsKey, blob, size) == size) {
    if (!servoTable.load(blob, size)) {
      DEBUG_PRINT_LN(F("Saved servo settings rejected; using defaults"));
    }
  }
  prefs.end();
}

bool storeServoSettings(const uint8_t* blob, size_t size) {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) return false;
  const bool ok = prefs.putBytes(kNvsKey, blob, size) == size;
  prefs.end();
  return ok;
}
