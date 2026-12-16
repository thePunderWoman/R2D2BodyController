#include "logic/servo_settings.h"

#include <string.h>

uint16_t percentToPulse(uint8_t pct, uint16_t closedUs, uint16_t openUs) {
  if (pct > 100) pct = 100;
  const int32_t range = (int32_t)openUs - (int32_t)closedUs;
  return (uint16_t)((int32_t)closedUs + range * pct / 100);
}

static uint32_t span(uint16_t a, uint16_t b) {
  return a > b ? (uint32_t)(a - b) : (uint32_t)(b - a);
}

// Maestro speed s moves 0.25 us per 10 ms, so d us take d * 40 / s ms. For a
// full move of d us in travelMs: s = d * 40 / travelMs, rounded up so the
// move is never slower than asked.
uint16_t maestroSpeedFor(uint16_t closedUs, uint16_t openUs, uint16_t travelMs) {
  const uint32_t distance = span(closedUs, openUs);
  if (travelMs == 0 || distance == 0) return 0;
  uint32_t speed = (distance * 40 + travelMs - 1) / travelMs;
  if (speed == 0) speed = 1;
  if (speed > kMaxMaestroSpeed) speed = kMaxMaestroSpeed;
  return (uint16_t)speed;
}

uint16_t travelMsFor(uint16_t closedUs, uint16_t openUs, uint16_t maestroSpeed) {
  if (maestroSpeed == 0) return 0;
  const uint32_t ms = span(closedUs, openUs) * 40 / maestroSpeed;
  return (uint16_t)(ms > 65535 ? 65535 : ms);
}

ServoTable::ServoTable(const ServoSettings* defaults, uint8_t count)
    : count_(count > kMaxServos ? kMaxServos : count) {
  memset(defaults_, 0, sizeof(defaults_));
  memcpy(defaults_, defaults, count_ * sizeof(ServoSettings));
  memcpy(live_, defaults_, sizeof(live_));
}

uint16_t ServoTable::percentUs(uint8_t i, uint8_t pct) const {
  return percentToPulse(pct, live_[i].closedUs, live_[i].openUs);
}

uint16_t ServoTable::clamp(uint8_t i, uint16_t us) const {
  const uint16_t a = live_[i].closedUs;
  const uint16_t b = live_[i].openUs;
  const uint16_t lo = a < b ? a : b;
  const uint16_t hi = a < b ? b : a;
  if (us < lo) return lo;
  if (us > hi) return hi;
  return us;
}

uint16_t ServoTable::maestroSpeed(uint8_t i) const {
  return maestroSpeed(i, live_[i].speedMs);
}

uint16_t ServoTable::maestroSpeed(uint8_t i, uint16_t travelMs) const {
  return maestroSpeedFor(live_[i].closedUs, live_[i].openUs, travelMs);
}

void ServoTable::reset(uint8_t i) {
  for (uint8_t n = 0; n < count_; n++) {
    if (i == kAll || i == n) live_[n] = defaults_[n];
  }
}

// Blob layout, little-endian: 'B' 'S', layout version, servo count, then per
// servo closedUs, openUs, speedMs (2 bytes each), hasAccel, accel, label,
// group (fixed-size, NUL-padded).
static const uint8_t kMagic0 = 'B';
static const uint8_t kMagic1 = 'S';
static const uint8_t kLayout = 1;

static void put16(uint8_t*& p, uint16_t v) {
  *p++ = (uint8_t)(v & 0xFF);
  *p++ = (uint8_t)(v >> 8);
}

static uint16_t get16(const uint8_t*& p) {
  const uint16_t v = (uint16_t)(p[0] | (p[1] << 8));
  p += 2;
  return v;
}

size_t ServoTable::save(uint8_t* out, size_t size) const {
  const size_t needed = kBlobHeader + count_ * kBlobPerServo;
  if (size < needed) return 0;
  uint8_t* p = out;
  *p++ = kMagic0;
  *p++ = kMagic1;
  *p++ = kLayout;
  *p++ = count_;
  for (uint8_t i = 0; i < count_; i++) {
    const ServoSettings& s = live_[i];
    put16(p, s.closedUs);
    put16(p, s.openUs);
    put16(p, s.speedMs);
    *p++ = s.hasAccel ? 1 : 0;
    *p++ = s.accel;
    memcpy(p, s.label, ServoSettings::kLabelSize);
    p += ServoSettings::kLabelSize;
    memcpy(p, s.group, ServoSettings::kGroupSize);
    p += ServoSettings::kGroupSize;
  }
  return needed;
}

static bool terminated(const uint8_t* p, size_t size) {
  return memchr(p, '\0', size) != nullptr;
}

static bool endOk(uint16_t us) { return us >= kMinEndUs && us <= kMaxEndUs; }

bool ServoTable::load(const uint8_t* in, size_t size) {
  if (size != kBlobHeader + count_ * kBlobPerServo) return false;
  if (in[0] != kMagic0 || in[1] != kMagic1 || in[2] != kLayout || in[3] != count_) return false;

  // Check everything before changing anything.
  ServoSettings loaded[kMaxServos];
  const uint8_t* p = in + kBlobHeader;
  for (uint8_t i = 0; i < count_; i++) {
    ServoSettings& s = loaded[i];
    s.closedUs = get16(p);
    s.openUs = get16(p);
    s.speedMs = get16(p);
    s.hasAccel = *p++ != 0;
    s.accel = *p++;
    if (!endOk(s.closedUs) || !endOk(s.openUs)) return false;
    if (!terminated(p, ServoSettings::kLabelSize)) return false;
    memcpy(s.label, p, ServoSettings::kLabelSize);
    p += ServoSettings::kLabelSize;
    if (!terminated(p, ServoSettings::kGroupSize)) return false;
    memcpy(s.group, p, ServoSettings::kGroupSize);
    p += ServoSettings::kGroupSize;
  }
  memcpy(live_, loaded, count_ * sizeof(ServoSettings));
  return true;
}
