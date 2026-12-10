// doors.h — door / utility-arm open-close toggles and their shared state.
#pragma once

#include <Arduino.h>
#include "config.h"
#include "logic/body_pose.h"

// Which doors and arms are open. Shared with sequences.cpp, which reads and
// resets these directly (Cantina, Scream, Flutter, overload all move the
// same servos and need to leave state consistent when they finish). The
// named flags below are references into doorFlags, so abortCleanup() and
// moveAllPanels() reset the same state the toggles read.
extern DoorFlags doorFlags;
extern bool& utilityArmOpen;
extern bool& topUtilityArmOpen;
extern bool& bottomUtilityArmOpen;
extern bool& leftDoorOpen;
extern bool& rightDoorOpen;
extern bool& cbiDoorOpen;
extern bool& dataDoorOpen;
extern bool& doorsOpen;
extern bool& cbi_dataOpen;

// Every door and arm, at the positions and speeds each all-panels move uses.
extern const ServoTarget CLOSE_ALL_TARGETS[NBR_SERVOS];            // resetServos(), abortCleanup()
extern const ServoTarget OPEN_ALL_TARGETS[NBR_SERVOS];             // OPENALL, :OP00
extern const ServoTarget MARCDUINO_CLOSE_ALL_TARGETS[NBR_SERVOS];  // :CL00

// The real servos, panel lights, periscope bus and vocalizer.
extern BodyOutputs& bodyOutputs;

// Stops whatever the body is doing (see abortCleanup() in
// logic/body_pose.h): default lights, every door and arm to rest without
// waiting, sound off, status LED off, periscope home if a body routine may
// still have it up. Runs when a sequence is interrupted and on every BD:STOP.
void stopEverything();

// VADER, DISCO and ALARM call this after sending a periscope routine that
// keeps it up for busyMs, so stopEverything() knows to home it.
void notePeriscopeRoutine(unsigned long busyMs);

// Utility-arm trigger (BD:TOPARMPCT<n> / BOTARMPCT<n> / UARMSPCT<n>, see
// logic/arm_trigger.h). armTriggerCommand() records a well-formed one (name
// without the BD: prefix) and returns false for anything else;
// applyArmTriggers() moves the arms to their newest values (called right
// after the serial poll); cancelArmTriggers() hands the arms back to
// whatever command comes next (called before every other command and by
// stopEverything()).
bool armTriggerCommand(const char* name);
void applyArmTriggers();
void cancelArmTriggers();

void resetServos();
void openEverything();
void UtilityArms();
void TopUtilityArm();
void BottomUtilityArm();
void Doors();
void openLeftDoor();
void openRightDoor();
void openCBIDoor();
void openDataDoor();
void openCBI_DataDoor();
