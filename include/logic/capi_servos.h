// capi_servos.h — the body's servos as the CAPI SERVO capability: lists them,
// moves them and changes their calibration. Hardware-free (no Arduino); the
// firmware supplies what touches the Maestro and storage through
// BodyServoIO.
//
// A MOVE or MOVES to 0 % or 100 % of a panel (every door and arm here is one)
// runs that panel's own close or open action: its lights, flag and BD: speed
// (see movePanel() in logic/body_pose.h). Any other MOVE or MOVES only moves
// the servo, at its speed_ms or the request's ms. While the ESTOP latch holds,
// MOVE, MOVES and HOME get ERR stopped and nothing moves.
#pragma once

#include <capabilities/board.h>

#include "logic/body_pose.h"
#include "logic/servo_settings.h"

// The fixed facts about one servo; its calibration is in the ServoTable, at
// the same index.
struct BodyServoSpec {
  const char* channelName;  // "M0": Maestro channel 0
  uint32_t legacyMask;      // 1 << n for the Marcduino panel number in :OPnn/:CLnn
  PanelSpec panel;
};

// What the handler needs from the hardware and the rest of the firmware.
class BodyServoIO {
 public:
  virtual ~BodyServoIO() {}
  virtual capabilities::ServoState state(uint8_t channel) = 0;
  virtual void relax(uint8_t channel) = 0;          // stop the pulse now
  virtual void closeAll() = 0;                     // every panel's close action
  virtual bool store(const uint8_t* blob, size_t size) = 0;  // SAVE
  // A CAPI write takes the servos back from the arm trigger, like any other
  // command does.
  virtual void takeControl() = 0;
  // True while the board's own stop holds motion (the ESTOP latch). MOVE and
  // HOME are then refused with `stopped`; RELAX, SET and the reads still work.
  virtual bool stopped() = 0;
};

class BodyServos : public capabilities::ServoHandler {
 public:
  // specs has table.count() entries, in the same order as the table.
  BodyServos(ServoTable& table, const BodyServoSpec* specs, BodyOutputs& out, DoorFlags& flags,
             BodyServoIO& io)
      : table_(table), specs_(specs), out_(out), flags_(flags), io_(io) {}

  uint8_t servoCount() override { return table_.count(); }
  void servoRecord(uint8_t index, capabilities::ServoRecord& record) override;
  capabilities::Result setServo(uint8_t index, const capabilities::Request& request) override;
  capabilities::Result moveServo(uint8_t index, const capabilities::ServoMove& move) override;
  capabilities::Result moveServos(uint32_t mask, const capabilities::ServoMove& move) override;
  capabilities::Result homeServos() override;
  capabilities::Result relaxServos(uint8_t index) override;
  capabilities::Result resetServos(uint8_t index) override;
  capabilities::Result saveServos() override;

 private:
  ServoTable& table_;
  const BodyServoSpec* specs_;
  BodyOutputs& out_;
  DoorFlags& flags_;
  BodyServoIO& io_;
};
