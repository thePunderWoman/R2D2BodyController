#include "maestro.h"
#include "config.h"
#include "logic/maestro_timing.h"
#include "servo_config.h"

HardwareSerial MaestroSerial(1);

void maestroSetTarget(uint8_t channel, uint16_t pulseUs)
{
  uint16_t target = pulseUs * 4; // Maestro units are quarter-microseconds
  uint8_t buf[4] = { 0x84, channel, (uint8_t)(target & 0x7F), (uint8_t)((target >> 7) & 0x7F) };
  MaestroSerial.write(buf, 4);
}

static inline void maestroSetSpeed(uint8_t channel, uint16_t speed)
{
  uint8_t buf[4] = { 0x87, channel, (uint8_t)(speed & 0x7F), (uint8_t)((speed >> 7) & 0x7F) };
  MaestroSerial.write(buf, 4);
}

static inline void maestroSetAcceleration(uint8_t channel, uint8_t accel)
{
  uint8_t buf[4] = { 0x89, channel, (uint8_t)(accel & 0x7F), (uint8_t)((accel >> 7) & 0x7F) };
  MaestroSerial.write(buf, 4);
}

// The acceleration last sent to each channel, or -1 for none since boot (the
// Maestro then uses its own setting from Maestro Control Center).
static int16_t servoAccelSent[NBR_SERVOS] = { -1, -1, -1, -1, -1, -1 };

// Sends the channel's acceleration when the servo table's differs from what
// the Maestro has. A servo with no acceleration set leaves the Maestro's own,
// unless one was sent since boot: then it goes back to 0 (unlimited, the
// Maestro's factory default).
static void syncAcceleration(uint8_t channel)
{
  const ServoSettings& s = servoTable[channel];
  int16_t want = s.hasAccel ? s.accel : (servoAccelSent[channel] < 0 ? -1 : 0);
  if (want < 0 || want == servoAccelSent[channel]) return;
  maestroSetAcceleration(channel, (uint8_t)want);
  servoAccelSent[channel] = s.hasAccel ? want : -1;
}

// Where each channel was last sent. Starts at the closed end, where
// resetServos() puts everything at boot.
static uint16_t servoLastPos[NBR_SERVOS] = {
  LEFT_DOOR_CLOSE_DEFAULT, RIGHT_DOOR_CLOSE_DEFAULT, CBI_DOOR_CLOSE_DEFAULT,
  DATA_DOOR_CLOSE_DEFAULT, BOTTOM_ARM_CLOSE_DEFAULT, TOP_ARM_CLOSE_DEFAULT
};
static unsigned long servoMovingUntil[NBR_SERVOS] = { 0 };
static unsigned long servoReleaseAt[NBR_SERVOS] = { 0 };
static bool servoReleased[NBR_SERVOS] = { true, true, true, true, true, true };
static bool servoHeld[NBR_SERVOS] = { false };

void holdServo(uint8_t servoIndex, bool hold)
{
  if (servoIndex < NBR_SERVOS) servoHeld[servoIndex] = hold;
}

void moveServo(uint8_t servoIndex, uint16_t pos, uint16_t speed)
{
  if (servoIndex >= NBR_SERVOS) return;
  pos = servoTable.clamp(servoIndex, pos); // the calibrated ends are the travel limits
  if (speed > kMaxMaestroSpeed) speed = kMaxMaestroSpeed;
  syncAcceleration(servoIndex);
  maestroSetSpeed(servoIndex, speed);
  maestroSetTarget(servoIndex, pos);

  // Same distance/speed math the Maestro itself uses internally (see the
  // comment above the SPEED #defines for why VarSpeedServo's old units
  // carry over 1:1) -- so this is a real completion-time estimate, not
  // just a guess reused from elsewhere.
  uint32_t duration = maestroMoveMs(servoLastPos[servoIndex], pos, speed);
  servoLastPos[servoIndex] = pos;
  servoMovingUntil[servoIndex] = millis() + duration;
  servoReleaseAt[servoIndex] = millis() + duration + SERVO_RELEASE_MARGIN_MS;
  servoReleased[servoIndex] = false;
}

void releaseServo(uint8_t servoIndex)
{
  if (servoIndex >= NBR_SERVOS) return;
  maestroSetTarget(servoIndex, 0);
  servoReleased[servoIndex] = true;
}

capabilities::ServoState servoState(uint8_t servoIndex)
{
  if (servoIndex >= NBR_SERVOS || servoReleased[servoIndex]) return capabilities::ServoState::kIdle;
  if ((long)(millis() - servoMovingUntil[servoIndex]) < 0) return capabilities::ServoState::kMoving;
  return capabilities::ServoState::kHeld;
}

void releaseIdleServos()
{
  unsigned long now = millis();
  for (uint8_t i = 0; i < NBR_SERVOS; i++) {
    if (!servoReleased[i] && !servoHeld[i] && now >= servoReleaseAt[i]) {
      maestroSetTarget(i, 0);
      servoReleased[i] = true;
    }
  }
}

void maestroHardReset()
{
  digitalWrite(MAESTRO_RST_PIN, LOW);
  delay(10);
  digitalWrite(MAESTRO_RST_PIN, HIGH);
}

// Get Errors (0x A1) — reading the bitmask also clears it on the Maestro,
// so this both fetches and acknowledges whatever tripped MAESTRO_ERR_PIN.
static inline uint16_t maestroGetErrors()
{
  MaestroSerial.write((uint8_t)0xA1);
  unsigned long start = millis();
  while (MaestroSerial.available() < 2) {
    if (millis() - start > 50) return 0; // timeout - nothing to report
  }
  uint8_t lo = MaestroSerial.read();
  uint8_t hi = MaestroSerial.read();
  return ((uint16_t)hi << 8) | lo;
}

void maestroReportErrors()
{
  uint16_t errors = maestroGetErrors();
  if (errors == 0) return;
  DEBUG_PRINT(F("Maestro error 0x"));
  DEBUG_PRINT_LN_DEC(errors, HEX);
  if (errors & 0x0001) DEBUG_PRINT_LN(F("  Serial Signal Error"));
  if (errors & 0x0002) DEBUG_PRINT_LN(F("  Serial Overrun Error"));
  if (errors & 0x0004) DEBUG_PRINT_LN(F("  Serial Buffer Full"));
  if (errors & 0x0008) DEBUG_PRINT_LN(F("  Serial CRC Error"));
  if (errors & 0x0010) DEBUG_PRINT_LN(F("  Serial Protocol Error"));
  if (errors & 0x0020) DEBUG_PRINT_LN(F("  Serial Timeout"));
  if (errors & 0x0040) DEBUG_PRINT_LN(F("  Script Stack Error"));
  if (errors & 0x0080) DEBUG_PRINT_LN(F("  Script Call Stack Error"));
  if (errors & 0x0100) DEBUG_PRINT_LN(F("  Script Program Counter Error"));
}
