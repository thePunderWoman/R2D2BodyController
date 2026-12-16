// serial_commands.h — WCB serial command parsing and dispatch.
#pragma once

#include <stddef.h>

#include "logic/command_runner.h"

// Reads and dispatches all three inbound command styles: BD:COMMAND (see
// doCommand()), CB<val>/DP<val> (legacy panel light forwarding), and
// :OP<nn>/:CL<nn>/:SE<nn> (Marcduino-style). Called from loop(); also runs
// any command that interrupted a sequence (see logic/command_runner.h).
void readSerial();

// The one CommandRunner: owns the single serial line reader, and backs
// waitTime() so a new command can interrupt a running sequence.
CommandRunner& commandRunner();

// BD:COMMAND dispatch — WIFI is handled directly (variable suffix); every
// other command is a name->function lookup in a static table (see
// serial_commands.cpp).
void doCommand(const char* cmd);

// The BD: command table, for CAPI CMD,LIST? (names without the BD: prefix).
size_t bdCommandCount();
const char* bdCommandName(size_t i);
const char* bdCommandDescription(size_t i);
