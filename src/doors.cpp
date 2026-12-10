#include "doors.h"
#include "config.h"
#include "bus.h"
#include "maestro.h"
#include "estop.h"
#include "vocalizer.h"
#include "logic/arm_trigger.h"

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

const ServoTarget CLOSE_ALL_TARGETS[NBR_SERVOS] = {
  {TOP_UTIL_ARM, TOP_ARM_CLOSE, UTILITYARMSSPEED3},
  {BOTTOM_UTIL_ARM, BOTTOM_ARM_CLOSE, UTILITYARMSSPEED3},
  {LEFT_DOOR, LEFT_DOOR_CLOSE, DOOR_CLOSE_SPEED},
  {RIGHT_DOOR, RIGHT_DOOR_CLOSE, DOOR_CLOSE_SPEED},
  {CBI_DOOR, CBI_DOOR_CLOSE, DOOR_CLOSE_SPEED},
  {DATA_DOOR, DATA_DOOR_CLOSE, DOOR_CLOSE_SPEED},
};

const ServoTarget OPEN_ALL_TARGETS[NBR_SERVOS] = {
  {TOP_UTIL_ARM, TOP_ARM_OPEN, UTILITYARMSSPEED2},
  {BOTTOM_UTIL_ARM, BOTTOM_ARM_OPEN, UTILITYARMSSPEED2},
  {LEFT_DOOR, LEFT_DOOR_OPEN, DOOR_OPEN_SPEED},
  {RIGHT_DOOR, RIGHT_DOOR_OPEN, DOOR_OPEN_SPEED},
  {CBI_DOOR, CBI_DOOR_OPEN, DOOR_OPEN_SPEED},
  {DATA_DOOR, DATA_DOOR_OPEN, DOOR_OPEN_SPEED},
};

const ServoTarget MARCDUINO_CLOSE_ALL_TARGETS[NBR_SERVOS] = {
  {TOP_UTIL_ARM, TOP_ARM_CLOSE, UTILITYARMSSPEED},
  {BOTTOM_UTIL_ARM, BOTTOM_ARM_CLOSE, UTILITYARMSSPEED},
  {LEFT_DOOR, LEFT_DOOR_CLOSE, DOOR_CLOSE_SPEED},
  {RIGHT_DOOR, RIGHT_DOOR_CLOSE, DOOR_CLOSE_SPEED},
  {CBI_DOOR, CBI_DOOR_CLOSE, DOOR_CLOSE_SPEED},
  {DATA_DOOR, DATA_DOOR_CLOSE, DOOR_CLOSE_SPEED},
};

// Thin adapter from the hardware-free cleanup logic to the real hardware.
class FirmwareBodyOutputs : public BodyOutputs {
 public:
  void moveServo(uint8_t channel, uint16_t pos, uint8_t speed) override {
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

static ArmTriggers armTriggers({TOP_UTIL_ARM, TOP_ARM_CLOSE, TOP_ARM_OPEN},
                               {BOTTOM_UTIL_ARM, BOTTOM_ARM_CLOSE, BOTTOM_ARM_OPEN},
                               ARM_TRIGGER_SPEED);

// An arm a trigger holds open stays powered; releaseIdleServos() skips it.
static void syncArmHolds() {
  holdServo(TOP_UTIL_ARM, armTriggers.top.held());
  holdServo(BOTTOM_UTIL_ARM, armTriggers.bottom.held());
}

bool armTriggerCommand(const char* name) { return armTriggers.handle(name); }

void applyArmTriggers() {
  if (armTriggers.apply(bodyOutputs, doorFlags)) syncArmHolds();
}

void cancelArmTriggers() {
  armTriggers.cancel();
  syncArmHolds();
}

void stopEverything() {
  DEBUG_PRINT_LN(F("Stop: abort cleanup"));
  cancelArmTriggers();
  abortCleanup(bodyOutputs, doorFlags, CLOSE_ALL_TARGETS, NBR_SERVOS,
               periscope, millis());
}

//-----------------------------------------------------
// Reset/Close All
//-----------------------------------------------------

void resetServos() {
  moveAllPanels(bodyOutputs, doorFlags, CLOSE_ALL_TARGETS, NBR_SERVOS, false);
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
    moveAllPanels(bodyOutputs, doorFlags, OPEN_ALL_TARGETS, NBR_SERVOS, true);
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

    moveServo(TOP_UTIL_ARM, TOP_ARM_CLOSE, UTILITYARMSSPEED);
    moveServo(BOTTOM_UTIL_ARM, BOTTOM_ARM_CLOSE, UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else if (topUtilityArmOpen) { //if top arm is open, open bottom
    DEBUG_PRINT_LN(F("Open bottom arm"));
    utilityArmOpen = true;
    bottomUtilityArmOpen = true;

    moveServo(BOTTOM_UTIL_ARM, BOTTOM_ARM_OPEN, UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else if (bottomUtilityArmOpen) { //if bottom arm is open, open top
    DEBUG_PRINT_LN(F("Open top arm"));
    utilityArmOpen = true;
    topUtilityArmOpen = true;

    moveServo(TOP_UTIL_ARM, TOP_ARM_OPEN, UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else { // Open both arms if closed
    DEBUG_PRINT_LN(F("Open utility arms"));
    utilityArmOpen = true;
    topUtilityArmOpen = true;
    bottomUtilityArmOpen = true;

    moveServo(TOP_UTIL_ARM, TOP_ARM_OPEN, UTILITYARMSSPEED);
    moveServo(BOTTOM_UTIL_ARM, BOTTOM_ARM_OPEN, UTILITYARMSSPEED);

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
    moveServo(BOTTOM_UTIL_ARM, BOTTOM_ARM_CLOSE, UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else if (topUtilityArmOpen) { // If the top arm is open, close it
    DEBUG_PRINT_LN(F("Close top utility arm"));
    topUtilityArmOpen = false;

    // Set Servo position to Close.
    moveServo(TOP_UTIL_ARM, TOP_ARM_CLOSE, UTILITYARMSSPEED); // close at moderate speed

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else { // Open the Top Arm Only
    DEBUG_PRINT_LN(F("Open top utility arm"));
    topUtilityArmOpen = true;

    // Set Servo position to Open.
    moveServo(TOP_UTIL_ARM, TOP_ARM_OPEN, UTILITYARMSSPEED); // open at moderate speed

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
    moveServo(TOP_UTIL_ARM, TOP_ARM_CLOSE, UTILITYARMSSPEED);

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else if (bottomUtilityArmOpen) { // If the bottom arm is open, close it
    DEBUG_PRINT_LN(F("Close bottom utility arm"));
    bottomUtilityArmOpen = false;

    // Set Servo position to Close.
    moveServo(BOTTOM_UTIL_ARM, BOTTOM_ARM_CLOSE, UTILITYARMSSPEED); // close at moderate speed

    if (!waitTime(1000)) return;  // wait on arm to reach position

  } else { // Open the Bottom Arm Only
    DEBUG_PRINT_LN(F("Open bottom utility arm"));
    bottomUtilityArmOpen = true;

    // Set Servo position to Open.
    moveServo(BOTTOM_UTIL_ARM, BOTTOM_ARM_OPEN, UTILITYARMSSPEED); // open at moderate speed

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

    moveServo(LEFT_DOOR, LEFT_DOOR_CLOSE, DOOR_CLOSE_SPEED);
    moveServo(RIGHT_DOOR, RIGHT_DOOR_CLOSE, DOOR_CLOSE_SPEED);
    moveServo(CBI_DOOR, CBI_DOOR_CLOSE, DOOR_CLOSE_SPEED);
    moveServo(DATA_DOOR, DATA_DOOR_CLOSE, DOOR_CLOSE_SPEED);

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

    moveServo(LEFT_DOOR, LEFT_DOOR_OPEN, DOOR_OPEN_SPEED);
    moveServo(RIGHT_DOOR, RIGHT_DOOR_OPEN, DOOR_OPEN_SPEED);
    moveServo(CBI_DOOR, CBI_DOOR_OPEN, DOOR_OPEN_SPEED);
    moveServo(DATA_DOOR, DATA_DOOR_OPEN, DOOR_OPEN_SPEED);

    if (!waitTime(1000)) return;

  }

  digitalWrite(STATUS_LED, LOW);
}

void openLeftDoor() {

  digitalWrite(STATUS_LED, HIGH);

  if (leftDoorOpen) {
    DEBUG_PRINT_LN(F("Close Left Door"));
    leftDoorOpen = false;
    moveServo(LEFT_DOOR, LEFT_DOOR_CLOSE, DOOR_CLOSE_SPEED);
    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    leftDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Left Door"));
    moveServo(LEFT_DOOR, LEFT_DOOR_OPEN, DOOR_OPEN_SPEED);
    if (!waitTime(1000)) return;
  }

  digitalWrite(STATUS_LED, LOW);
}

void openRightDoor() {
  digitalWrite(STATUS_LED, HIGH);

  if (rightDoorOpen) {
    DEBUG_PRINT_LN(F("Close Right Door"));
    rightDoorOpen = false;
    moveServo(RIGHT_DOOR, RIGHT_DOOR_CLOSE, DOOR_CLOSE_SPEED);
    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    rightDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Right Door"));
    moveServo(RIGHT_DOOR, RIGHT_DOOR_OPEN, DOOR_OPEN_SPEED);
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
    moveServo(CBI_DOOR, CBI_DOOR_CLOSE, DOOR_CLOSE_SPEED);

    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    cbiDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Charge Bay Door"));

    sendPanelLightCommand("CBION");
    moveServo(CBI_DOOR, CBI_DOOR_OPEN, DOOR_OPEN_SPEED);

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
    moveServo(DATA_DOOR, DATA_DOOR_CLOSE, DOOR_CLOSE_SPEED);

    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    dataDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Data Port Door"));

    sendPanelLightCommand("DPON");
    moveServo(DATA_DOOR, DATA_DOOR_OPEN, DOOR_OPEN_SPEED);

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
    moveServo(CBI_DOOR, CBI_DOOR_CLOSE, DOOR_CLOSE_SPEED);
    moveServo(DATA_DOOR, DATA_DOOR_CLOSE, DOOR_CLOSE_SPEED);

    if (!waitTime(1000)) return; // wait on door to reach position

  } else {
    cbi_dataOpen = true;
    cbiDoorOpen = true;
    dataDoorOpen = true;
    DEBUG_PRINT_LN(F("Open Charge Bay & Data Door"));

    sendPanelLightCommand("ALLON");
    moveServo(CBI_DOOR, CBI_DOOR_OPEN, DOOR_OPEN_SPEED);
    moveServo(DATA_DOOR, DATA_DOOR_OPEN, DOOR_OPEN_SPEED);

    if (!waitTime(1000)) return;
  }

  digitalWrite(STATUS_LED, LOW);
}
