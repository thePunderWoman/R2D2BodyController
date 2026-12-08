#include "logic/command_runner.h"

#include <stdint.h>
#include <string.h>

static bool startsWith(const char* s, const char* prefix) {
  return strncmp(s, prefix, strlen(prefix)) == 0;
}

LineAction classifyLine(const char* line, bool (*isKnownBd)(const char* name)) {
  if (startsWith(line, "BD:")) {
    const char* name = line + 3;
    if (strcmp(name, "ESTOP") == 0) return LineAction::Estop;
    if (strcmp(name, "STOP") == 0) return LineAction::Stop;
    if (startsWith(name, "WIFI")) return LineAction::Inline;
    return isKnownBd(name) ? LineAction::Preempt : LineAction::Ignore;
  }
  if (startsWith(line, "CB") || startsWith(line, "DP")) return LineAction::Inline;
  if (startsWith(line, ":OP") || startsWith(line, ":CL") || startsWith(line, ":SE")) {
    return LineAction::Preempt;
  }
  return LineAction::Ignore;
}

void CommandRunner::poll() {
  runInterrupting();

  int c;
  while ((c = io_.readByte()) >= 0) {
    if (!reader_.feed((char)c)) continue;

    // Copy first: the command may wait, which feeds the reader again.
    char line[LineReader::kMaxLine + 1];
    strcpy(line, reader_.line());

    switch (classifyLine(line, isKnownBd_)) {
      case LineAction::Estop:   io_.estop(); break;
      case LineAction::Stop:    io_.cleanup(); break;
      case LineAction::Preempt:
      case LineAction::Inline:  io_.dispatch(line); break;
      case LineAction::Ignore:  break;
    }
    runInterrupting();
  }
}

bool CommandRunner::wait(unsigned long ms) {
  if (hasPending_) return false;

  const unsigned long start = io_.now();
  // 32-bit like millis() on the ESP32, so the subtraction survives its wrap.
  while ((uint32_t)(io_.now() - start) < ms) {
    int c;
    while ((c = io_.readByte()) >= 0) {
      if (!reader_.feed((char)c)) continue;

      char line[LineReader::kMaxLine + 1];
      strcpy(line, reader_.line());

      switch (classifyLine(line, isKnownBd_)) {
        case LineAction::Estop:
          io_.estop();
          return false;  // only reached in tests: hardware ESTOP never returns
        case LineAction::Stop:
        case LineAction::Preempt:
          strcpy(pending_, line);
          hasPending_ = true;
          return false;
        case LineAction::Inline:
          io_.dispatch(line);
          break;
        case LineAction::Ignore:
          break;
      }
    }
    io_.idle();
  }
  return true;
}

// Handles the line that interrupted a sequence, now that the sequence has
// returned. If that line is itself interrupted, the loop handles the next.
void CommandRunner::runInterrupting() {
  while (hasPending_) {
    char line[LineReader::kMaxLine + 1];
    strcpy(line, pending_);
    hasPending_ = false;

    io_.cleanup();
    if (classifyLine(line, isKnownBd_) == LineAction::Stop) continue;
    io_.dispatch(line);
  }
}
