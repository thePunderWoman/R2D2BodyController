#include "sequences.h"
#include "config.h"
#include "bus.h"
#include "maestro.h"
#include "estop.h"
#include "doors.h"
#include "vocalizer.h"

// How long past a periscope routine's own :PW wait stopEverything() should
// still home the periscope: time to raise it, plus slack. Past that, the
// routine's trailing :PH has lowered it already.
static const unsigned long PERISCOPE_SLACK_MS = 10000;

// Events
void Leia() {
  digitalWrite(STATUS_LED, HIGH);

  disableMuse();
  HCR.StopEmote();

  playLeia();

  if (!waitTime(3000)) return; // wait 3 seconds
  enableMuse();

  digitalWrite(STATUS_LED, LOW);
}

void LeiaFull() {
  digitalWrite(STATUS_LED, HIGH);

  disableMuse();
  HCR.StopEmote();

  playLeiaFull();

  if (!waitTime(40000)) return; // wait 40 seconds
  enableMuse();

  digitalWrite(STATUS_LED, LOW);
}

void Vader() {
  digitalWrite(STATUS_LED, HIGH);

  // set the periscope to the up position, lights to sith mode, and rotate
  sendBusCommand(":PL4:PP100:PR30:PW60:PH");
  notePeriscopeRoutine(60000UL + PERISCOPE_SLACK_MS);

  playVader();

  digitalWrite(STATUS_LED, LOW);
}

void RockMarch() {
  digitalWrite(STATUS_LED, HIGH);

  playRockMarch();
  digitalWrite(STATUS_LED, LOW);
}

void Disco() {
  digitalWrite(STATUS_LED, HIGH);

  // set the periscope to the up position, lights to sparkle mode, and rotate
  sendBusCommand(":PL7:PP100:PR30:PW14:PH");
  notePeriscopeRoutine(14000UL + PERISCOPE_SLACK_MS);

  playDisco();

  digitalWrite(STATUS_LED, LOW);
}

void Theme() {
  digitalWrite(STATUS_LED, HIGH);

  playSWTheme();
  digitalWrite(STATUS_LED, LOW);
}

void BattleAlarm() {
  digitalWrite(STATUS_LED, HIGH);

  playBattleAlarm();
  digitalWrite(STATUS_LED, LOW);
}

void Clones() {
  digitalWrite(STATUS_LED, HIGH);

  playClones();
  digitalWrite(STATUS_LED, LOW);
}

void Duel() {
  digitalWrite(STATUS_LED, HIGH);

  playDuel();
  digitalWrite(STATUS_LED, LOW);
}

void LukeJabba() {
  digitalWrite(STATUS_LED, HIGH);

  playLukeJabba();
  digitalWrite(STATUS_LED, LOW);
}

void Throne() {
  digitalWrite(STATUS_LED, HIGH);

  playThrone();
  digitalWrite(STATUS_LED, LOW);
}

void Cantina() {
  digitalWrite(STATUS_LED, HIGH);

  // Doors alternate open/closed in time with the beat (130 BPM = ~461 ms/beat).
  // Left-to-right order: LEFT, DATA, CBI, RIGHT.
  // Even positions (LEFT, CBI) open while odd positions (DATA, RIGHT) close, then flip.
  const unsigned long BEAT_MS = 923; // every 2 beats at 130 BPM
  const unsigned long DURATION = 15000; // matches the 15-second clip length
  if (!waitTime(88)) return;
  const int CANTINA_SPEED = 200;        // fast enough to land on the beat

  const int TOP_ARM_HALF    = percentUs(TOP_UTIL_ARM, 50);
  const int BOTTOM_ARM_HALF = percentUs(BOTTOM_UTIL_ARM, 50);

  sendPanelLightCommand("ALLON");
  sendPanelLightCommand("SCHEME CYBERPUNK");

  playCantina();

  bool evenOpen = true;
  unsigned long endTime = millis() + DURATION;

  while (millis() < endTime) {
    if (evenOpen) {
      moveServo(LEFT_DOOR, openUs(LEFT_DOOR), CANTINA_SPEED);
      moveServo(DATA_DOOR, closedUs(DATA_DOOR), CANTINA_SPEED);
      moveServo(CBI_DOOR, openUs(CBI_DOOR), CANTINA_SPEED);
      moveServo(RIGHT_DOOR, closedUs(RIGHT_DOOR), CANTINA_SPEED);
      moveServo(TOP_UTIL_ARM, TOP_ARM_HALF, CANTINA_SPEED);
      moveServo(BOTTOM_UTIL_ARM, closedUs(BOTTOM_UTIL_ARM), CANTINA_SPEED);
    } else {
      moveServo(LEFT_DOOR, closedUs(LEFT_DOOR), CANTINA_SPEED);
      moveServo(DATA_DOOR, openUs(DATA_DOOR), CANTINA_SPEED);
      moveServo(CBI_DOOR, closedUs(CBI_DOOR), CANTINA_SPEED);
      moveServo(RIGHT_DOOR, openUs(RIGHT_DOOR), CANTINA_SPEED);
      moveServo(TOP_UTIL_ARM, closedUs(TOP_UTIL_ARM), CANTINA_SPEED);
      moveServo(BOTTOM_UTIL_ARM, BOTTOM_ARM_HALF, CANTINA_SPEED);
    }
    evenOpen = !evenOpen;
    if (!waitTime(BEAT_MS)) return;
  }

  // Close everything and clean up
  moveServo(LEFT_DOOR, closedUs(LEFT_DOOR), DOOR_CLOSE_SPEED);
  moveServo(DATA_DOOR, closedUs(DATA_DOOR), DOOR_CLOSE_SPEED);
  moveServo(CBI_DOOR, closedUs(CBI_DOOR), DOOR_CLOSE_SPEED);
  moveServo(RIGHT_DOOR, closedUs(RIGHT_DOOR), DOOR_CLOSE_SPEED);
  moveServo(TOP_UTIL_ARM, closedUs(TOP_UTIL_ARM), UTILITYARMSSPEED);
  moveServo(BOTTOM_UTIL_ARM, closedUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED);

  if (!waitTime(1000)) return;

  sendPanelLightCommand("SCHEME CLASSIC");
  sendPanelLightCommand("ALLOFF");

  leftDoorOpen = false;
  rightDoorOpen = false;
  cbiDoorOpen = false;
  dataDoorOpen = false;
  doorsOpen = false;
  cbi_dataOpen = false;
  utilityArmOpen = false;
  topUtilityArmOpen = false;
  bottomUtilityArmOpen = false;

  digitalWrite(STATUS_LED, LOW);
}

void overload() {
  digitalWrite(STATUS_LED, HIGH);

  randomSeed(analogRead(0));

  const uint8_t NUM_PANELS = 6;
  const uint8_t panels[]    = { TOP_UTIL_ARM,      BOTTOM_UTIL_ARM,      LEFT_DOOR,          RIGHT_DOOR,          CBI_DOOR,          DATA_DOOR          };
  const int panelOpen[]     = { openUs(TOP_UTIL_ARM),       openUs(BOTTOM_UTIL_ARM),      openUs(LEFT_DOOR),     openUs(RIGHT_DOOR),     openUs(CBI_DOOR),     openUs(DATA_DOOR)     };
  const int panelClose[]    = { closedUs(TOP_UTIL_ARM),      closedUs(BOTTOM_UTIL_ARM),     closedUs(LEFT_DOOR),    closedUs(RIGHT_DOOR),    closedUs(CBI_DOOR),    closedUs(DATA_DOOR)    };

  // Shuffle panel order, then pick 2 or 3 to participate
  uint8_t order[] = { 0, 1, 2, 3, 4, 5 };
  for (int i = NUM_PANELS - 1; i > 0; i--) {
    int j = random(i + 1);
    uint8_t tmp = order[i]; order[i] = order[j]; order[j] = tmp;
  }
  uint8_t count = random(2, 4); // 2 or 3 panels

  sendPanelLightCommand("ALLON");
  sendPanelLightCommand("CBIMODE 6"); // first-pass guess: a glitchy/erratic mode

  overloadEmote();

  // Lost-connection drift: each selected panel sluggishly creeps to a random
  // position up to halfway open, then stops as if it lost signal.
  for (uint8_t i = 0; i < count; i++) {
    uint8_t pi = order[i];
    int pos = panelClose[pi] + (long)(panelOpen[pi] - panelClose[pi]) * random(10, 51) / 100;
    moveServo(panels[pi], pos, OVERLOAD_DRIFT_SPEED);
    if (!waitTime(random(400, 900))) return;
  }

  if (!waitTime(2500)) return; // hold the glitched pose

  // Snap closed
  for (uint8_t i = 0; i < count; i++) {
    moveServo(panels[order[i]], panelClose[order[i]], SCREAM_SPEED);
  }

  sendPanelLightCommand("CBIMODE 0");
  sendPanelLightCommand("ALLOFF");

  if (!waitTime(800)) return;

  doorsOpen = false;
  leftDoorOpen = false;
  rightDoorOpen = false;
  cbi_dataOpen = false;
  cbiDoorOpen = false;
  dataDoorOpen = false;
  utilityArmOpen = false;
  topUtilityArmOpen = false;
  bottomUtilityArmOpen = false;

  digitalWrite(STATUS_LED, LOW);
}

void alarm() {
  digitalWrite(STATUS_LED, HIGH);

  // set the periscope to the up position, lights to sith mode, and rotate
  sendBusCommand(":PL4:PP100:PR30:PW9:PH");
  notePeriscopeRoutine(9000UL + PERISCOPE_SLACK_MS);

  playImperialAlarm();

  digitalWrite(STATUS_LED, LOW);
}

void stepBack() {
  digitalWrite(STATUS_LED, HIGH);

  playStepBack();

  digitalWrite(STATUS_LED, LOW);
}

//-----------------------------------------------------
// Heartbeat Sequence
//-----------------------------------------------------

void heart() {
  digitalWrite(STATUS_LED, HIGH);

  // Heartbeat: thump-thump...thump-thump...thump-thump
  // Door lifts open then snaps closed — the snap IS the thump.
  // Lifts a little under halfway open for a visible pulse. Percent of the
  // CBI door's travel, so they follow its calibration (41 % and 35 % were
  // 1500 and 1540 us at the old fixed 1780 closed / 1100 open).
  const uint16_t HEARTBEAT_LIFT_1 = percentUs(CBI_DOOR, 41);  // lift before first thump (bigger)
  const uint16_t HEARTBEAT_LIFT_2 = percentUs(CBI_DOOR, 35);  // lift before second thump (slightly smaller)
  #define HEARTBEAT_SPEED      200  // fast snap for a crisp thump

  sendPanelLightCommand("CBION");
  sendPanelLightCommand("CBIMODE 4"); // heart shape in red

  playLove();

  for (int i = 0; i < 3; i++) {
    // lift then snap shut — first thump; flash heart on the snap
    moveServo(CBI_DOOR, HEARTBEAT_LIFT_1, HEARTBEAT_SPEED);
    if (!waitTime(120)) return;
    moveServo(CBI_DOOR, closedUs(CBI_DOOR), HEARTBEAT_SPEED);
    if (!waitTime(100)) return;

    // lift then snap shut — second thump (softer); flash heart on the snap
    moveServo(CBI_DOOR, HEARTBEAT_LIFT_2, HEARTBEAT_SPEED);
    if (!waitTime(100)) return;
    moveServo(CBI_DOOR, closedUs(CBI_DOOR), HEARTBEAT_SPEED);

    // pause between heartbeat pairs
    if (!waitTime(700)) return;
  }

  sendPanelLightCommand("CBIMODE 0");
  sendPanelLightCommand("CBIOFF");

  digitalWrite(STATUS_LED, LOW);
}

//-----------------------------------------------------
// Flutter Sequence
//-----------------------------------------------------

void Flutter() {
  digitalWrite(STATUS_LED, HIGH);

  const int RIGHT_DOOR_HALF = percentUs(RIGHT_DOOR, 50);
  const int CBI_DOOR_HALF   = percentUs(CBI_DOOR, 50);
  const int DATA_DOOR_HALF  = percentUs(DATA_DOOR, 50);
  const int LEFT_DOOR_HALF  = percentUs(LEFT_DOOR, 50);

  // Right-to-left order across the body: RIGHT, CBI, DATA, LEFT
  const uint8_t doors[]    = { RIGHT_DOOR,           CBI_DOOR,           DATA_DOOR,           LEFT_DOOR           };
  const int doorHalf[]     = { RIGHT_DOOR_HALF,      CBI_DOOR_HALF,      DATA_DOOR_HALF,      LEFT_DOOR_HALF      };
  const int doorClose[]    = { closedUs(RIGHT_DOOR),     closedUs(CBI_DOOR),     closedUs(DATA_DOOR),     closedUs(LEFT_DOOR)     };

  sendPanelLightCommand("ALLON");

  // Wave open, right to left, each door lifting halfway
  for (uint8_t i = 0; i < 4; i++) {
    moveServo(doors[i], doorHalf[i], FLUTTER_SPEED);
    if (!waitTime(FLUTTER_STAGGER_MS)) return;
  }

  if (!waitTime(FLUTTER_HOLD_MS)) return; // hold halfway open

  // Wave close, right to left
  for (uint8_t i = 0; i < 4; i++) {
    moveServo(doors[i], doorClose[i], FLUTTER_SPEED);
    if (!waitTime(FLUTTER_STAGGER_MS)) return;
  }

  if (!waitTime(500)) return; // wait on last door to reach position

  sendPanelLightCommand("ALLOFF");

  doorsOpen = false;
  leftDoorOpen = false;
  rightDoorOpen = false;
  cbi_dataOpen = false;
  cbiDoorOpen = false;
  dataDoorOpen = false;

  digitalWrite(STATUS_LED, LOW);
}

//---------------------------------------------
// S C R E A M
//---------------------------------------------
void Scream() {

  digitalWrite(STATUS_LED, HIGH);

  sendPanelLightCommand("ALLON");
  sendPanelLightCommand("PERSONALITY EXCITED");

  playScream();

  for (int i = 0; i < 7; i++) {

    DEBUG_PRINT(F("Loop:"));
    DEBUG_PRINT_LN(i + 1);
    moveServo(LEFT_DOOR, openUs(LEFT_DOOR), SCREAM_SPEED);
    moveServo(DATA_DOOR, openUs(DATA_DOOR), SCREAM_SPEED);

    moveServo(RIGHT_DOOR, closedUs(RIGHT_DOOR), SCREAM_SPEED);
    moveServo(CBI_DOOR, closedUs(CBI_DOOR), SCREAM_SPEED);

    moveServo(TOP_UTIL_ARM, percentUs(TOP_UTIL_ARM, 47), 255);  // a little under half open
    moveServo(BOTTOM_UTIL_ARM, closedUs(BOTTOM_UTIL_ARM), 255);

    if (!waitTime(150)) return;

    moveServo(LEFT_DOOR, closedUs(LEFT_DOOR), SCREAM_SPEED);
    moveServo(DATA_DOOR, closedUs(DATA_DOOR), SCREAM_SPEED);

    moveServo(RIGHT_DOOR, openUs(RIGHT_DOOR), SCREAM_SPEED);
    moveServo(CBI_DOOR, openUs(CBI_DOOR), SCREAM_SPEED);

    moveServo(TOP_UTIL_ARM, closedUs(TOP_UTIL_ARM), 255); // open at moderate speed
    moveServo(BOTTOM_UTIL_ARM, percentUs(BOTTOM_UTIL_ARM, 52), 255);  // a little over half open

    if (!waitTime(150)) return;

  }

  DEBUG_PRINT_LN(F("Close everything"));

  moveServo(TOP_UTIL_ARM, closedUs(TOP_UTIL_ARM), UTILITYARMSSPEED);
  moveServo(BOTTOM_UTIL_ARM, closedUs(BOTTOM_UTIL_ARM), UTILITYARMSSPEED);
  moveServo(LEFT_DOOR, closedUs(LEFT_DOOR), DOOR_CLOSE_SPEED);
  moveServo(RIGHT_DOOR, closedUs(RIGHT_DOOR), DOOR_CLOSE_SPEED);
  moveServo(CBI_DOOR, closedUs(CBI_DOOR), DOOR_CLOSE_SPEED);
  moveServo(DATA_DOOR, closedUs(DATA_DOOR), DOOR_CLOSE_SPEED);

  sendPanelLightCommand("PERSONALITY NORMAL");
  sendPanelLightCommand("ALLOFF");

  if (!waitTime(1000)) return; // wait on arm to reach position

  doorsOpen = false;
  leftDoorOpen = false;
  rightDoorOpen = false;
  cbi_dataOpen = false;
  cbiDoorOpen = false;
  dataDoorOpen = false;
  utilityArmOpen = false;
  topUtilityArmOpen = false;
  bottomUtilityArmOpen = false;

  digitalWrite(STATUS_LED, LOW);
}
