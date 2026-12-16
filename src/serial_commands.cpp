#include "serial_commands.h"
#include <string.h>
#include <stdlib.h>
#include "config.h"
#include "bus.h"
#include "maestro.h"
#include "estop.h"
#include "doors.h"
#include "sequences.h"
#include "vocalizer.h"
#include "web_page.h"
#include "logic/command_runner.h"
#include "logic/arm_trigger.h"
#include "logic/capi_link.h"
#include "capi.h"
#include "wcb_mesh.h"

unsigned long loopTime; // Time variable

// CB<val>\n  — charge bay panel command (from WCB, forwarded to RGB-DPL)
// DP<val>\n  — data panel command (from WCB, forwarded to RGB-DPL)
// val encoding (legacy, kept for compatibility with existing WCB behavior):
// (seq * 10000) + (speed * 100) + duration_seconds.
// seq 0 = resume normal animation (bright), seq 1 = go dark/disabled.
// CB/DP address the CBI matrix and Data Panel independently, so they map to
// RGB-DPL's per-zone CBION/CBIOFF and DPON/DPOFF rather than the blanket
// ALLON/ALLOFF. speed/duration still have no direct RGB-DPL equivalent.
static void doCBILEDCommand(long val) {
  uint8_t seq = (uint8_t)(val / 10000);
  sendPanelLightCommand(seq == 1 ? "CBIOFF" : "CBION");
}

static void doDPLEDCommand(long val) {
  uint8_t seq = (uint8_t)(val / 10000);
  sendPanelLightCommand(seq == 1 ? "DPOFF" : "DPON");
}

// Marcduino body panel numbering used here:
// 0=all  1=top arm  2=bottom arm  3=left door  4=right door  5=CBI  6=data panel
// Adjust to match your body master's panel assignment if needed.
static void doMarcduinoOpen(uint8_t panel) {
  switch (panel) {
    case 0:
      moveAllPanels(bodyOutputs, doorFlags, openAllTargets(), NBR_SERVOS, true);
      if (!waitTime(900)) return;
      break;
    case 1:
      if (topUtilityArmOpen) return;
      topUtilityArmOpen = true;
      moveServo(TOP_UTIL_ARM, openUs(TOP_UTIL_ARM), UTILITYARMSSPEED);
      if (!waitTime(900)) return;
      break;
    case 2:
      if (bottomUtilityArmOpen) return;
      bottomUtilityArmOpen = true;
      moveServo(BOTTOM_UTIL_ARM, openUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED);
      if (!waitTime(900)) return;
      break;
    case 3:
      if (leftDoorOpen) return;
      leftDoorOpen = true;
      moveServo(LEFT_DOOR, openUs(LEFT_DOOR), DOOR_OPEN_SPEED);
      if (!waitTime(900)) return;
      break;
    case 4:
      if (rightDoorOpen) return;
      rightDoorOpen = true;
      moveServo(RIGHT_DOOR, openUs(RIGHT_DOOR), DOOR_OPEN_SPEED);
      if (!waitTime(900)) return;
      break;
    case 5:
      if (cbiDoorOpen) return;
      cbiDoorOpen = true;
      sendPanelLightCommand("CBION");
      moveServo(CBI_DOOR, openUs(CBI_DOOR), DOOR_OPEN_SPEED);
      if (!waitTime(900)) return;
      break;
    case 6:
      if (dataDoorOpen) return;
      dataDoorOpen = true;
      sendPanelLightCommand("DPON");
      moveServo(DATA_DOOR, openUs(DATA_DOOR), DOOR_OPEN_SPEED);
      if (!waitTime(900)) return;
      break;
  }
}

static void doMarcduinoClose(uint8_t panel) {
  switch (panel) {
    case 0:
      moveAllPanels(bodyOutputs, doorFlags, marcduinoCloseAllTargets(), NBR_SERVOS, false);
      if (!waitTime(900)) return;
      break;
    case 1:
      if (!topUtilityArmOpen) return;
      topUtilityArmOpen = false;
      moveServo(TOP_UTIL_ARM, closedUs(TOP_UTIL_ARM), UTILITYARMSSPEED);
      if (!waitTime(900)) return;
      break;
    case 2:
      if (!bottomUtilityArmOpen) return;
      bottomUtilityArmOpen = false;
      moveServo(BOTTOM_UTIL_ARM, closedUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED);
      if (!waitTime(900)) return;
      break;
    case 3:
      if (!leftDoorOpen) return;
      leftDoorOpen = false;
      moveServo(LEFT_DOOR, closedUs(LEFT_DOOR), DOOR_CLOSE_SPEED);
      if (!waitTime(900)) return;
      break;
    case 4:
      if (!rightDoorOpen) return;
      rightDoorOpen = false;
      moveServo(RIGHT_DOOR, closedUs(RIGHT_DOOR), DOOR_CLOSE_SPEED);
      if (!waitTime(900)) return;
      break;
    case 5:
      if (!cbiDoorOpen) return;
      cbiDoorOpen = false;
      sendPanelLightCommand("CBIOFF");
      moveServo(CBI_DOOR, closedUs(CBI_DOOR), DOOR_CLOSE_SPEED);
      if (!waitTime(900)) return;
      break;
    case 6:
      if (!dataDoorOpen) return;
      dataDoorOpen = false;
      sendPanelLightCommand("DPOFF");
      moveServo(DATA_DOOR, closedUs(DATA_DOOR), DOOR_CLOSE_SPEED);
      if (!waitTime(900)) return;
      break;
  }
}

// :OP<nn>  :CL<nn>  :SE<nn>
static void doMarcduinoCommand(const char* cmd) {
  cancelArmTriggers();  // these move the arms too: take them back from the trigger
  if (strncmp(cmd, "OP", 2) == 0) {
    doMarcduinoOpen((uint8_t)atoi(cmd + 2));
  } else if (strncmp(cmd, "CL", 2) == 0) {
    doMarcduinoClose((uint8_t)atoi(cmd + 2));
  } else if (strncmp(cmd, "SE", 2) == 0) {
    switch (atoi(cmd + 2)) {
      case 0: resetServos(); break;
      case 1: Scream(); break;
    }
  }
}

// Wrapper so RESET fits the plain void() shape the command table expects,
// while keeping its original multi-step behavior (debug log + full reset).
static void doReset() {
  DEBUG_PRINT_LN(F("Got reset message"));
  resetServos();
  resetVocalizer();
  digitalWrite(STATUS_LED, HIGH);
}

// Wrapper so MRESET fits the plain void() shape the command table expects.
static void doMaestroReset() {
  DEBUG_PRINT_LN(F("Maestro hard reset"));
  maestroHardReset();
}

struct SerialCommand {
  const char* name;
  void (*fn)();
  const char* description;  // for CAPI CMD,LIST? (0-128 chars)
};

// BD:COMMAND dispatch table. To add a new command, add one line here — no
// other change needed; a name in this table also interrupts a running
// sequence (see logic/command_runner.h) and is listed to CAPI clients (see
// capi.cpp). ESTOP, STOP and WIFI aren't here:
// the CommandRunner handles ESTOP and STOP itself, and WIFI is matched by
// prefix below since it takes a variable suffix (WIFI/WIFI0/WIFI1). Neither
// are the arm triggers (TOPARMPCT<n>, BOTARMPCT<n>, UARMSPCT<n>), which take a
// 0-100 suffix; see logic/arm_trigger.h.
static const SerialCommand COMMAND_TABLE[] = {
  {"MRESET", doMaestroReset, "Hard-reset the Maestro servo controller"},
  {"RESET", doReset, "Close all doors and arms, reset the vocalizer"},
  {"VADER", Vader, "Imperial March sequence"},
  {"ROCKMARCH", RockMarch, "Rock march audio"},
  {"THEME", Theme, "Star Wars theme sequence"},
  {"BATTLEALARM", BattleAlarm, "Battle alarm audio"},
  {"CLONES", Clones, "Clones audio"},
  {"DUEL", Duel, "Duel audio"},
  {"LUKEJABBA", LukeJabba, "Luke and Jabba audio"},
  {"THRONE", Throne, "Throne room audio"},
  {"CANTINA", Cantina, "Cantina Band sequence"},
  {"SCREAM", Scream, "Scream sequence: doors, arms, lights and audio"},
  {"LEIA", Leia, "Leia message with full body sequence"},
  {"LEIAFULL", LeiaFull, "Full Leia message"},
  {"OVERLOAD", overload, "Overload glitch sequence"},
  {"UARMS", UtilityArms, "Toggle both utility arms"},
  {"DOORS", Doors, "Toggle all four doors"},
  {"LDOOR", openLeftDoor, "Toggle the left door"},
  {"RDOOR", openRightDoor, "Toggle the right door"},
  {"OPENALL", openEverything, "Open all doors and arms, or close them if all are open"},
  {"CBIDOOR", openCBIDoor, "Toggle the CBI door"},
  {"DATADOOR", openDataDoor, "Toggle the data panel door"},
  {"CBIDATADOOR", openCBI_DataDoor, "Toggle the CBI and data panel doors together"},
  {"TOPARM", TopUtilityArm, "Toggle the top utility arm"},
  {"BOTARM", BottomUtilityArm, "Toggle the bottom utility arm"},
  {"HELLO", playHello, "Hello audio"},
  {"ALARM", alarm, "Imperial alarm audio"},
  {"HEART", heart, "Heartbeat sequence: CBI door thumps, lights and audio"},
  {"DISCO", Disco, "Disco audio"},
  {"FLUTTER", Flutter, "Door flutter wave sequence"},
  {"STEPBACK", stepBack, "Step back audio"},
  {"SEAGULLS", playSeagulls, "Seagulls audio"},
  {"RASPBERRY", playRaspberry, "Raspberry audio"},
  {"FORCEBEWITHYOU", playForceBeWithYou, "May the Force be with you audio"},
};
static const size_t COMMAND_TABLE_LEN = sizeof(COMMAND_TABLE) / sizeof(COMMAND_TABLE[0]);

static bool isKnownBdCommand(const char* name) {
  if (ArmTriggers::isCommand(name)) return true;
  for (size_t i = 0; i < COMMAND_TABLE_LEN; i++) {
    if (strcmp(name, COMMAND_TABLE[i].name) == 0) return true;
  }
  return false;
}

size_t bdCommandCount() { return COMMAND_TABLE_LEN; }
const char* bdCommandName(size_t i) { return COMMAND_TABLE[i].name; }
const char* bdCommandDescription(size_t i) { return COMMAND_TABLE[i].description; }

void doCommand(const char* cmd) {
  loopTime = millis();
  DEBUG_PRINT(F("Serial command: "));
  DEBUG_PRINT_LN(cmd);

  // Arm trigger: only records the value; readSerial() moves the arm right
  // after the poll. No cleanup, lights or anything else.
  if (armTriggerCommand(cmd)) return;

  if (strncmp(cmd, "WIFI", 4) == 0) {
    // WIFI0 = off, WIFI1 = on, bare WIFI = toggle — matches the
    // #APWIFI[0|1] / #PWIFI[0|1] convention used by AstroPixelsPlus and the
    // Periscope, just under our own BD: prefix.
    char suffix = cmd[4];
    // Wi-Fi off also takes the WCB mesh down: CAPI then answers on UART0.
    if (suffix == '0') {
      DEBUG_PRINT_LN(F("WiFi off"));
      stopOTAWebServer();
      capiPathLost(CapiPath::kMesh);
    } else if (suffix == '1') {
      DEBUG_PRINT_LN(F("WiFi on"));
      startOTAWebServer();
    } else if (otaWebServerRunning) {
      DEBUG_PRINT_LN(F("WiFi off"));
      stopOTAWebServer();
      capiPathLost(CapiPath::kMesh);
    } else {
      DEBUG_PRINT_LN(F("WiFi on"));
      startOTAWebServer();
    }
    return;
  }

  for (size_t i = 0; i < COMMAND_TABLE_LEN; i++) {
    if (strcmp(cmd, COMMAND_TABLE[i].name) == 0) {
      cancelArmTriggers();  // this command owns the arms now
      COMMAND_TABLE[i].fn();
      return;
    }
  }
}

// Runs one complete line the CommandRunner classified as Preempt or Inline.
static void dispatchLine(const char* line) {
  if (strncmp(line, "BD:", 3) == 0) {
    doCommand(line + 3);
  } else if (strncmp(line, "CB", 2) == 0) {
    doCBILEDCommand(atol(line + 2));
  } else if (strncmp(line, "DP", 2) == 0) {
    doDPLEDCommand(atol(line + 2));
  } else if (line[0] == ':') {
    doMarcduinoCommand(line + 1);
  }
}

// Thin adapter from the hardware-free CommandRunner to the real UART, the
// WCB mesh (CAPI lines only) and CAPI.
class FirmwareRunnerIO : public RunnerIO {
 public:
  unsigned long now() override { return millis(); }
  int readByte() override {
    return COMMAND_SERIAL.available() ? COMMAND_SERIAL.read() : -1;
  }
  // While a sequence waits: servo release, the mesh (so CAPI requests are
  // still received and answered) and CAPI replies.
  void idle() override {
    releaseIdleServos();
    updateWCBMesh();
    capiPoll();
  }
  void dispatch(const char* line, uint8_t origin) override {
    if (CapiLink::isCapi(line)) {
      capiHandle(line, origin);
    } else {
      dispatchLine(line);
    }
  }
  void estop() override { performEStop(); }
  void cleanup() override { stopEverything(); }
  bool nextLine(char* line, uint8_t& origin) override { return takeMeshCapiLine(line, origin); }
  LineAction classifyCapi(const char* line, uint8_t origin) override {
    return capiClassify(line, origin);
  }
};

static FirmwareRunnerIO runnerIO;
static CommandRunner runner(runnerIO, isKnownBdCommand);

CommandRunner& commandRunner() { return runner; }

// Arm trigger values read by this poll move the arms at once, newest only.
void readSerial() {
  runner.poll();
  applyArmTriggers();
}
