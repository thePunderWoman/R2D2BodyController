#include "doors.h"
#include "config.h"
#include "bus.h"
#include "maestro.h"
#include "estop.h"
#include "vocalizer.h"
#include "logic/arm_trigger.h"
#include "servo_config.h"

DoorFlags doorFlags;
bool& utilityArmOpen = doorFlags.utilityArm;
bool& topUtilityArmOpen = doorFlags.topArm;
bool& bottomUtilityArmOpen = doorFlags.bottomArm;
bool& leftDoorOpen = doorFlags.left;
bool& rightDoorOpen = doorFlags.right;
bool& cbiDoorOpen = doorFlags.cbi;
bool& dataDoorOpen = doorFlags.data;
bool& doorsOpen = doorFlags.doors;
bool& cbi_dataOpen = doorFlags.cbiData;

// The all-panels moves, built from the live calibration each time, since a
// CAPI SET can change the ends at any time.
static ServoTarget targetsBuf[NBR_SERVOS];

static const ServoTarget* allTargets(bool open, uint16_t armSpeed, uint16_t doorSpeed) {
  static const uint8_t order[NBR_SERVOS] = {
    TOP_UTIL_ARM, BOTTOM_UTIL_ARM, LEFT_DOOR, RIGHT_DOOR, CBI_DOOR, DATA_DOOR
  };
  for (uint8_t i = 0; i < NBR_SERVOS; i++) {
    const uint8_t ch = order[i];
    const bool arm = ch == TOP_UTIL_ARM || ch == BOTTOM_UTIL_ARM;
    targetsBuf[i] = {ch, open ? openUs(ch) : closedUs(ch), arm ? armSpeed : doorSpeed};
  }
  return targetsBuf;
}

const ServoTarget* closeAllTargets() { return allTargets(false, UTILITYARMSSPEED3, DOOR_CLOSE_SPEED); }
const ServoTarget* openAllTargets() { return allTargets(true, UTILITYARMSSPEED2, DOOR_OPEN_SPEED); }
const ServoTarget* marcduinoCloseAllTargets() {
  return allTargets(false, UTILITYARMSSPEED, DOOR_CLOSE_SPEED);
}

// Each door and arm as a panel, in Maestro channel order, for CAPI MOVE 0 %
// and 100 %: the same flag, lights and speeds as its BD: command.
const PanelSpec PANELS[NBR_SERVOS] = {
  {LEFT_DOOR, &DoorFlags::left, nullptr, nullptr, DOOR_OPEN_SPEED, DOOR_CLOSE_SPEED},
  {RIGHT_DOOR, &DoorFlags::right, nullptr, nullptr, DOOR_OPEN_SPEED, DOOR_CLOSE_SPEED},
  {CBI_DOOR, &DoorFlags::cbi, "CBION", "CBIOFF", DOOR_OPEN_SPEED, DOOR_CLOSE_SPEED},
  {DATA_DOOR, &DoorFlags::data, "DPON", "DPOFF", DOOR_OPEN_SPEED, DOOR_CLOSE_SPEED},
  {BOTTOM_UTIL_ARM, &DoorFlags::bottomArm, nullptr, nullptr, UTILITYARMSSPEED, UTILITYARMSSPEED},
  {TOP_UTIL_ARM, &DoorFlags::topArm, nullptr, nullptr, UTILITYARMSSPEED, UTILITYARMSSPEED},
};

// Thin adapter from the hardware-free cleanup logic to the real hardware.
class FirmwareBodyOutputs : public BodyOutputs {
 public:
  void moveServo(uint8_t channel, uint16_t pos, uint16_t speed) override {
    ::moveServo(channel, pos, speed);
  }
  void panelLight(const char* cmd) override { sendPanelLightCommand(cmd); }
  void busCommand(const char* cmd) override { sendBusCommand(cmd); }
  void stopSound() override { resetVocalizer(); }
  void statusLed(bool on) override { digitalWrite(STATUS_LED, on ? HIGH : LOW); }
};

static FirmwareBodyOutputs firmwareBodyOutputs;
BodyOutputs& bodyOutputs = firmwareBodyOutputs;

static PeriscopeTracker periscope;

void notePeriscopeRoutine(unsigned long busyMs) {
  periscope.started(millis(), busyMs);
}

//-----------------------------------------------------
// Utility-arm trigger
//-----------------------------------------------------

static_assert(ARM_TRIGGER_SPEED > 0, "ARM_TRIGGER_SPEED 0 would be unlimited speed");

// The ends come from the live calibration in applyArmTriggers(), not here:
// this runs before setup() has loaded it.
static ArmTriggers armTriggers({TOP_UTIL_ARM, 0, 0}, {BOTTOM_UTIL_ARM, 0, 0}, ARM_TRIGGER_SPEED);

// An arm a trigger holds open stays powered; releaseIdleServos() skips it.
static void syncArmHolds() {
  holdServo(TOP_UTIL_ARM, armTriggers.top.held());
  holdServo(BOTTOM_UTIL_ARM, armTriggers.bottom.held());
}

bool armTriggerCommand(const char* name) { return armTriggers.handle(name); }

void applyArmTriggers() {
  armTriggers.setServos({TOP_UTIL_ARM, closedUs(TOP_UTIL_ARM), openUs(TOP_UTIL_ARM)},
                        {BOTTOM_UTIL_ARM, closedUs(BOTTOM_UTIL_ARM), openUs(BOTTOM_UTIL_ARM)});
  if (armTriggers.apply(bodyOutputs, doorFlags)) syncArmHolds();
}

void cancelArmTriggers() {
  armTriggers.cancel();
  syncArmHolds();
}

void stopEverything() {
  DEBUG_PRINT_LN(F("Stop: abort cleanup"));
  cancelArmTriggers();
  abortCleanup(bodyOutputs, doorFlags, closeAllTargets(), NBR_SERVOS,
               periscope, millis());
}

//-----------------------------------------------------
// Reset/Close All
//-----------------------------------------------------

void closeAllPanels() {
  moveAllPanels(bodyOutputs, doorFlags, closeAllTargets(), NBR_SERVOS, false);
}

void resetServos() {
  closeAllPanels();
  waitTime(600); // wait on servos
}
//-----------------------------------------------------
// Open/Close Everything
//-----------------------------------------------------

void openEverything() {

  digitalWrite(STATUS_LED, HIGH);

  //If everything is open, close everything.
  if (doorsOpen && cbi_dataOpen && utilityArmOpen) {
    resetServos();

  } else { //Open everything
    moveAllPanels(bodyOutputs, doorFlags, openAllTargets(), NBR_SERVOS, true);
    if (!waitTime(1000)) return; // wait on servos
  }

  digitalWrite(STATUS_LED, LOW);
}

//------------------------------------------------------------------
// Open/Close both Utility Arms
void UtilityArms() {

  digitalWrite(STATUS_LED, HIGH);

  //if both arms were opened individually, utilityArmOpen is true
  if (topUtilityArmOpen && bottomUtilityArmOpen) {
    utilityArmOpen = true;
  }

  // If the Arms are open then close them
  if (utilityArmOpen) {
    DEBUG_PRINT_LN(F("Close utility arms"));
    utilityArmOpen = false;
    topUtilityArmOpen = false;
    bottomUtilityArmOpen = false;

    moveServo(TOP_UTIL_ARM, closedUs(TOP_UTIL_ARM), UTILITYARMSSPEED);
    moveServo(BOTTOM_UTIL_ARM, closedUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else if (topUtilityArmOpen) { //if top arm is open, open bottom
    DEBUG_PRINT_LN(F("Open bottom arm"));
    utilityArmOpen = true;
    bottomUtilityArmOpen = true;

    moveServo(BOTTOM_UTIL_ARM, openUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else if (bottomUtilityArmOpen) { //if bottom arm is open, open top
    DEBUG_PRINT_LN(F("Open top arm"));
    utilityArmOpen = true;
    topUtilityArmOpen = true;

    moveServo(TOP_UTIL_ARM, openUs(TOP_UTIL_ARM), UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else { // Open both arms if closed
    DEBUG_PRINT_LN(F("Open utility arms"));
    utilityArmOpen = true;
    topUtilityArmOpen = true;
    bottomUtilityArmOpen = true;

    moveServo(TOP_UTIL_ARM, openUs(TOP_UTIL_ARM), UTILITYARMSSPEED);
    moveServo(BOTTOM_UTIL_ARM, openUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  }

  digitalWrite(STATUS_LED, LOW);
}

//------------------------------------------------------------------
// Open/Close Top Utility Arm
void TopUtilityArm() {

  digitalWrite(STATUS_LED, HIGH);

  if (utilityArmOpen) { // If both the Arms are open, close the bottom one
    DEBUG_PRINT_LN(F("Close bottom utility arm"));
    topUtilityArmOpen = true;
    bottomUtilityArmOpen = false;
    utilityArmOpen = false;

    // pull arms slightly beyond closed to make sure they're really closed. Will vary on your droid
    moveServo(BOTTOM_UTIL_ARM, closedUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else if (topUtilityArmOpen) { // If the top arm is open, close it
    DEBUG_PRINT_LN(F("Close top utility arm"));
    topUtilityArmOpen = false;

    // Set Servo position to Close.
    moveServo(TOP_UTIL_ARM, closedUs(TOP_UTIL_ARM), UTILITYARMSSPEED); // close at moderate speed

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else { // Open the Top Arm Only
    DEBUG_PRINT_LN(F("Open top utility arm"));
    topUtilityArmOpen = true;

    // Set Servo position to Open.
    moveServo(TOP_UTIL_ARM, openUs(TOP_UTIL_ARM), UTILITYARMSSPEED); // open at moderate speed

    if (!waitTime(1000)) return;  // wait on arm to reach position

  }

  digitalWrite(STATUS_LED, LOW);
}

//------------------------------------------------------------------
// Open/Close Bottom Utility Arm
void BottomUtilityArm() {

  digitalWrite(STATUS_LED, HIGH);

  if (utilityArmOpen) { // If both the Arms are open, close the top one
    DEBUG_PRINT_LN(F("Close top utility arm"));
    topUtilityArmOpen = false;
    bottomUtilityArmOpen = true;
    utilityArmOpen = false;

    // pull arms slightly beyond closed to make sure they're really closed. Will vary on your droid
    moveServo(TOP_UTIL_ARM, closedUs(TOP_UTIL_ARM), UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else if (bottomUtilityArmOpen) { // If the bottom arm is open, close it
    DEBUG_PRINT_LN(F("Close bottom utility arm"));
    bottomUtilityArmOpen = false;

    // Set Servo position to Close.
    moveServo(BOTTOM_UTIL_ARM, closedUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED); // close at moderate speed

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else { // Open the Bottom Arm Only
    DEBUG_PRINT_LN(F("Open bottom utility arm"));
    bottomUtilityArmOpen = true;

    // Set Servo position to Open.
    moveServo(BOTTOM_UTIL_ARM, openUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED); // open at moderate speed

    if (!waitTime(1000)) return;  // wait on arm to reach position

  }

  digitalWrite(STATUS_LED, LOW);
}

//-----------------------------------------------------
// D O O R S
//-----------------------------------------------------

void Doors() {

  digitalWrite(STATUS_LED, HIGH);

  //if doors were opened individually, doorsOpen is true
  if (leftDoorOpen && rightDoorOpen && cbiDoorOpen && dataDoorOpen) {
    doorsOpen = true;
  }

  // If the Doors are open then close them
  if (doorsOpen) {
    DEBUG_PRINT_LN(F("Close doors"));
    doorsOpen = false;
    leftDoorOpen = false;
    rightDoorOpen = false;
    cbiDoorOpen = false;
    dataDoorOpen = false;
    cbi_dataOpen = false;

    moveServo(LEFT_DOOR, closedUs(LEFT_DOOR), DOOR_CLOSE_SPEED);
    moveServo(RIGHT_DOOR, closedUs(RIGHT_DOOR), DOOR_CLOSE_SPEED);
    moveServo(CBI_DOOR, closedUs(CBI_DOOR), DOOR_CLOSE_SPEED);
    moveServo(DATA_DOOR, closedUs(DATA_DOOR), DOOR_CLOSE_SPEED);

    sendPanelLightCommand("ALLOFF");

    if (!waitTime(1000)) return; // wait on arm to reach position

  } else {
    DEBUG_PRINT_LN(F("Open doors"));
    doorsOpen = true;
    leftDoorOpen = true;
    rightDoorOpen = true;
    cbi_dataOpen = true;
    cbiDoorOpen = true;
    dataDoorOpen = true;

    sendPanelLightCommand("ALLON");

    moveServo(LEFT_DOOR, openUs(LEFT_DOOR), DOOR_OPEN_SPEED);
    moveServo(RIGHT_DOOR, openUs(RIGHT_DOOR), DOOR_OPEN_SPEED);
    moveServo(CBI_DOOR, openUs(CBI_DOOR), DOOR_OPEN_SPEED);
    moveServo(DATA_DOOR, openUs(DATA_DOOR), DOOR_OPEN_SPEED);

    if (!waitTime(1000)) return;

  }

  digitalWrite(STATUS_LED, LOW);
}

void openLeftDoor() {

  digitalWrite(STATUS_LED, HIGH);

  if (leftDoorOpen) {
    DEBUG_PRINT_LN(F("Close Left Door"));
    leftDoorOpen = false;
    moveServo(LEFT_DOOR, closedUs(LEFT_DOOR), DOOR_CLOSE_SPEED);
    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    leftDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Left Door"));
    moveServo(LEFT_DOOR, openUs(LEFT_DOOR), DOOR_OPEN_SPEED);
    if (!waitTime(1000)) return;
  }

  digitalWrite(STATUS_LED, LOW);
}

void openRightDoor() {
  digitalWrite(STATUS_LED, HIGH);

  if (rightDoorOpen) {
    DEBUG_PRINT_LN(F("Close Right Door"));
    rightDoorOpen = false;
    moveServo(RIGHT_DOOR, closedUs(RIGHT_DOOR), DOOR_CLOSE_SPEED);
    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    rightDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Right Door"));
    moveServo(RIGHT_DOOR, openUs(RIGHT_DOOR), DOOR_OPEN_SPEED);
    if (!waitTime(1000)) return;
  }

  digitalWrite(STATUS_LED, LOW);
}

void openCBIDoor() {
  digitalWrite(STATUS_LED, HIGH);

  if (cbiDoorOpen) {
    DEBUG_PRINT_LN(F("Close Charge Bay Door"));
    cbiDoorOpen = false;
    sendPanelLightCommand("CBIOFF");
    moveServo(CBI_DOOR, closedUs(CBI_DOOR), DOOR_CLOSE_SPEED);

    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    cbiDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Charge Bay Door"));

    sendPanelLightCommand("CBION");
    moveServo(CBI_DOOR, openUs(CBI_DOOR), DOOR_OPEN_SPEED);

    if (!waitTime(1000)) return;
  }

  digitalWrite(STATUS_LED, LOW);
}

void openDataDoor() {
  digitalWrite(STATUS_LED, HIGH);

  if (dataDoorOpen) {
    DEBUG_PRINT_LN(F("Close Data Port Door"));
    dataDoorOpen = false;
    sendPanelLightCommand("DPOFF");
    moveServo(DATA_DOOR, closedUs(DATA_DOOR), DOOR_CLOSE_SPEED);

    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    dataDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Data Port Door"));

    sendPanelLightCommand("DPON");
    moveServo(DATA_DOOR, openUs(DATA_DOOR), DOOR_OPEN_SPEED);

    if (!waitTime(1000)) return;
  }

  digitalWrite(STATUS_LED, LOW);
}

void openCBI_DataDoor() {
  digitalWrite(STATUS_LED, HIGH);

  //if doors were opened individually, cbi_dataOpen is true
  if (cbiDoorOpen && dataDoorOpen) {
    cbi_dataOpen = true;
  }

  if (cbi_dataOpen) {
    DEBUG_PRINT_LN(F("Close Charge Bay & Data Door"));
    cbi_dataOpen = false;
    cbiDoorOpen = false;
    dataDoorOpen = false;

    sendPanelLightCommand("ALLOFF");
    moveServo(CBI_DOOR, closedUs(CBI_DOOR), DOOR_CLOSE_SPEED);
    moveServo(DATA_DOOR, closedUs(DATA_DOOR), DOOR_CLOSE_SPEED);

    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    cbi_dataOpen = true;
    cbiDoorOpen = true;
    dataDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Charge Bay & Data Door"));

    sendPanelLightCommand("ALLON");
    moveServo(CBI_DOOR, openUs(CBI_DOOR), DOOR_OPEN_SPEED);
    moveServo(DATA_DOOR, openUs(DATA_DOOR), DOOR_OPEN_SPEED);

    if (!waitTime(1000)) return;
  }

  digitalWrite(STATUS_LED, LOW);
}
