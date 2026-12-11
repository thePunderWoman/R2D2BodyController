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
      moveAllPanels(bodyOutputs, doorFlags, OPEN_ALL_TARGETS, NBR_SERVOS, true);
      if (!waitTime(900)) return;
      break;
    case 1:
      if (topUtilityArmOpen) return;
      topUtilityArmOpen = true;
      moveServo(TOP_UTIL_ARM, TOP_ARM_OPEN, UTILITYARMSSPEED);
      if (!waitTime(900)) return;
      break;
    case 2:
      if (bottomUtilityArmOpen) return;
      bottomUtilityArmOpen = true;
      moveServo(BOTTOM_UTIL_ARM, BOTTOM_ARM_OPEN, UTILITYARMSSPEED);
      if (!waitTime(900)) return;
      break;
    case 3:
      if (leftDoorOpen) return;
      leftDoorOpen = true;
      moveServo(LEFT_DOOR, LEFT_DOOR_OPEN, DOOR_OPEN_SPEED);
      if (!waitTime(900)) return;
      break;
    case 4:
      if (rightDoorOpen) return;
      rightDoorOpen = true;
      moveServo(RIGHT_DOOR, RIGHT_DOOR_OPEN, DOOR_OPEN_SPEED);
      if (!waitTime(900)) return;
      break;
    case 5:
      if (cbiDoorOpen) return;
      cbiDoorOpen = true;
      sendPanelLightCommand("CBION");
      moveServo(CBI_DOOR, CBI_DOOR_OPEN, DOOR_OPEN_SPEED);
      if (!waitTime(900)) return;
      break;
    case 6:
      if (dataDoorOpen) return;
      dataDoorOpen = true;
      sendPanelLightCommand("DPON");
      moveServo(DATA_DOOR, DATA_DOOR_OPEN, DOOR_OPEN_SPEED);
      if (!waitTime(900)) return;
      break;
  }
}

static void doMarcduinoClose(uint8_t panel) {
  switch (panel) {
    case 0:
      moveAllPanels(bodyOutputs, doorFlags, MARCDUINO_CLOSE_ALL_TARGETS, NBR_SERVOS, false);
      if (!waitTime(900)) return;
      break;
    case 1:
      if (!topUtilityArmOpen) return;
      topUtilityArmOpen = false;
      moveServo(TOP_UTIL_ARM, TOP_ARM_CLOSE, UTILITYARMSSPEED);
      if (!waitTime(900)) return;
      break;
    case 2:
      if (!bottomUtilityArmOpen) return;
      bottomUtilityArmOpen = false;
      moveServo(BOTTOM_UTIL_ARM, BOTTOM_ARM_CLOSE, UTILITYARMSSPEED);
      if (!waitTime(900)) return;
      break;
    case 3:
      if (!leftDoorOpen) return;
      leftDoorOpen = false;
      moveServo(LEFT_DOOR, LEFT_DOOR_CLOSE, DOOR_CLOSE_SPEED);
      if (!waitTime(900)) return;
      break;
    case 4:
      if (!rightDoorOpen) return;
      rightDoorOpen = false;
      moveServo(RIGHT_DOOR, RIGHT_DOOR_CLOSE, DOOR_CLOSE_SPEED);
      if (!waitTime(900)) return;
      break;
    case 5:
      if (!cbiDoorOpen) return;
      cbiDoorOpen = false;
      sendPanelLightCommand("CBIOFF");
      moveServo(CBI_DOOR, CBI_DOOR_CLOSE, DOOR_CLOSE_SPEED);
      if (!waitTime(900)) return;
      break;
    case 6:
      if (!dataDoorOpen) return;
      dataDoorOpen = false;
      sendPanelLightCommand("DPOFF");
      moveServo(DATA_DOOR, DATA_DOOR_CLOSE, DOOR_CLOSE_SPEED);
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
};

// BD:COMMAND dispatch table. To add a new command, add one line here — no
// other change needed; a name in this table also interrupts a running
// sequence (see logic/command_runner.h). ESTOP, STOP and WIFI aren't here:
// the CommandRunner handles ESTOP and STOP itself, and WIFI is matched by
// prefix below since it takes a variable suffix (WIFI/WIFI0/WIFI1). Neither
// are the arm triggers (TOPARMPCT<n>, BOTARMPCT<n>, UARMSPCT<n>), which take a
// 0-100 suffix; see logic/arm_trigger.h.
static const SerialCommand COMMAND_TABLE[] = {
  {"MRESET", doMaestroReset},
  {"RESET", doReset},
  {"VADER", Vader},
  {"ROCKMARCH", RockMarch},
  {"THEME", Theme},
  {"BATTLEALARM", BattleAlarm},
  {"CLONES", Clones},
  {"DUEL", Duel},
  {"LUKEJABBA", LukeJabba},
  {"THRONE", Throne},
  {"CANTINA", Cantina},
  {"SCREAM", Scream},
  {"LEIA", Leia},
  {"LEIAFULL", LeiaFull},
  {"OVERLOAD", overload},
  {"UARMS", UtilityArms},
  {"DOORS", Doors},
  {"LDOOR", openLeftDoor},
  {"RDOOR", openRightDoor},
  {"OPENALL", openEverything},
  {"CBIDOOR", openCBIDoor},
  {"DATADOOR", openDataDoor},
  {"CBIDATADOOR", openCBI_DataDoor},
  {"TOPARM", TopUtilityArm},
  {"BOTARM", BottomUtilityArm},
  {"HELLO", playHello},
  {"ALARM", alarm},
  {"HEART", heart},
  {"DISCO", Disco},
  {"FLUTTER", Flutter},
  {"STEPBACK", stepBack},
  {"SEAGULLS", playSeagulls},
  {"RASPBERRY", playRaspberry},
  {"FORCEBEWITHYOU", playForceBeWithYou},
};
static const size_t COMMAND_TABLE_LEN = sizeof(COMMAND_TABLE) / sizeof(COMMAND_TABLE[0]);

static bool isKnownBdCommand(const char* name) {
  if (ArmTriggers::isCommand(name)) return true;
  for (size_t i = 0; i < COMMAND_TABLE_LEN; i++) {
    if (strcmp(name, COMMAND_TABLE[i].name) == 0) return true;
  }
  return false;
}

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
    if (suffix == '0') {
      DEBUG_PRINT_LN(F("WiFi off"));
      stopOTAWebServer();
    } else if (suffix == '1') {
      DEBUG_PRINT_LN(F("WiFi on"));
      startOTAWebServer();
    } else if (otaWebServerRunning) {
      DEBUG_PRINT_LN(F("WiFi off"));
      stopOTAWebServer();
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

// Thin adapter from the hardware-free CommandRunner to the real UART.
class FirmwareRunnerIO : public RunnerIO {
 public:
  unsigned long now() override { return millis(); }
  int readByte() override {
    return COMMAND_SERIAL.available() ? COMMAND_SERIAL.read() : -1;
  }
  void idle() override { releaseIdleServos(); }
  void dispatch(const char* line) override { dispatchLine(line); }
  void estop() override { performEStop(); }
  void cleanup() override { stopEverything(); }
};

static FirmwareRunnerIO runnerIO;
static CommandRunner runner(runnerIO, isKnownBdCommand);

CommandRunner& commandRunner() { return runner; }

// Arm trigger values read by this poll move the arms at once, newest only.
void readSerial() {
  runner.poll();
  applyArmTriggers();
}
