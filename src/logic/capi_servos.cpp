#include "logic/capi_servos.h"

#include <string.h>

using capabilities::ErrorReason;
using capabilities::Request;
using capabilities::Result;
using capabilities::ServoField;
using capabilities::ServoMove;
using capabilities::ServoRecord;
using capabilities::Span;

void BodyServos::servoRecord(uint8_t index, ServoRecord& record) {
  const ServoSettings& s = table_[index];
  const BodyServoSpec& spec = specs_[index];
  record.channel = Span::of(spec.channelName);
  record.group = Span::of(s.group);
  record.legacyMask = spec.legacyMask;
  record.flags = Span::of("P");
  record.closedUs = s.closedUs;
  record.openUs = s.openUs;
  record.speedMs = s.speedMs;
  record.hasAccel = s.hasAccel;
  record.accel = s.accel;
  record.state = io_.state(spec.panel.channel);
  record.label = Span::of(s.label);
}

static bool copyText(char* dest, size_t size, Span text) {
  if (text.size >= size) return false;
  memcpy(dest, text.data, text.size);
  dest[text.size] = '\0';
  return true;
}

Result BodyServos::setServo(uint8_t index, const Request& request) {
  ServoSettings& s = table_.live(index);
  switch (request.field) {
    case ServoField::kClosed:
    case ServoField::kOpen:
      if (request.value < kMinEndUs || request.value > kMaxEndUs) {
        return Result::failure(ErrorReason::kRange);
      }
      (request.field == ServoField::kClosed ? s.closedUs : s.openUs) = request.value;
      return Result::success();
    case ServoField::kSpeed:
      s.speedMs = request.value;
      return Result::success();
    case ServoField::kAccel:
      if (request.hasValue && request.value > 255) return Result::failure(ErrorReason::kRange);
      s.hasAccel = request.hasValue;
      s.accel = request.hasValue ? (uint8_t)request.value : 0;
      return Result::success();
    case ServoField::kLabel:
      if (!copyText(s.label, sizeof(s.label), request.text)) {
        return Result::failure(ErrorReason::kRange);
      }
      return Result::success();
    case ServoField::kGroup:
      if (!copyText(s.group, sizeof(s.group), request.text)) {
        return Result::failure(ErrorReason::kRange);
      }
      return Result::success();
  }
  return Result::failure(ErrorReason::kUnknown);
}

Result BodyServos::moveServo(uint8_t index, const ServoMove& move) {
  if (io_.stopped()) return Result::failure(ErrorReason::kStopped);
  io_.takeControl();
  const PanelSpec& panel = specs_[index].panel;
  if (move.percent && (move.percentValue == 0 || move.percentValue == 100)) {
    const bool open = move.percentValue == 100;
    const uint16_t speed = move.hasMs ? table_.maestroSpeed(index, move.ms)
                                      : (open ? panel.openSpeed : panel.closeSpeed);
    movePanel(out_, flags_, panel, open, move.us, speed);
    return Result::success();
  }
  const uint16_t speed = move.hasMs ? table_.maestroSpeed(index, move.ms)
                                    : table_.maestroSpeed(index);
  out_.moveServo(panel.channel, move.us, speed);
  return Result::success();
}

Result BodyServos::homeServos() {
  if (io_.stopped()) return Result::failure(ErrorReason::kStopped);
  io_.takeControl();
  io_.closeAll();
  return Result::success();
}

Result BodyServos::relaxServos(uint8_t index) {
  io_.takeControl();
  for (uint8_t i = 0; i < table_.count(); i++) {
    if (index == capabilities::kAllItems || index == i) io_.relax(specs_[i].panel.channel);
  }
  return Result::success();
}

Result BodyServos::resetServos(uint8_t index) {
  table_.reset(index == capabilities::kAllItems ? ServoTable::kAll : index);
  return Result::success();
}

Result BodyServos::saveServos() {
  uint8_t blob[ServoTable::kMaxBlobSize];
  const size_t size = table_.save(blob, sizeof(blob));
  if (size == 0 || !io_.store(blob, size)) return Result::failure(ErrorReason::kStorage);
  return Result::success();
}
