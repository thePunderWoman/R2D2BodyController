// capi.h — the board's CAPI (PunderWorks CapabilitiesAPI) answerer: the roll
// call, discovery, the SERVO capability (the six doors and arms) and the CMD
// capability (the BD: commands). The protocol logic is in src/logic/
// (capi_link, capi_servos, capi_commands); this wires it to the hardware.
//
// Requests arrive on UART0 and the WCB mesh through the CommandRunner (see
// serial_commands.cpp), so a MOVE interrupts a running sequence like any
// body command does.
#pragma once

#include <stdint.h>

#include "logic/capi_link.h"
#include "logic/command_runner.h"

// Call once from setup(), after loadServoSettings().
void capiBegin();

// Sends reply lines that are due (the delayed roll call, the next line of a
// long reply). Called from loop() and while a sequence waits.
void capiPoll();

LineAction capiClassify(const char* line, uint8_t origin);
void capiHandle(const char* line, uint8_t origin);
void capiPathLost(CapiPath path);

// The firmware id CAPI reports: FIRMWARE_VERSION plus the git commit, as the
// build script sets it (see scripts/build_info.py).
const char* capiFirmware();
