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

// Every source but UART0 only carries CAPI lines.
LineAction CommandRunner::classify(const char* line, uint8_t origin) {
  if (strncmp(line, "CAPI,", 5) == 0) return io_.classifyCapi(line, origin);
  if (origin != 0) return LineAction::Ignore;
  return classifyLine(line, isKnownBd_);
}

// The next complete line, from UART0 first, then from other links.
bool CommandRunner::nextInput(char* line, uint8_t& origin) {
  int c;
  while ((c = io_.readByte()) >= 0) {
    if (!reader_.feed((char)c)) continue;
    // Copy first: the command may wait, which feeds the reader again.
    strcpy(line, reader_.line());
    origin = 0;
    return true;
  }
  return io_.nextLine(line, origin);
}

// Handles one line. While waiting, a line that interrupts is held for
// runInterrupting(), and false ends the wait.
bool CommandRunner::take(const char* line, uint8_t origin, bool waiting) {
  const LineAction action = classify(line, origin);
  switch (action) {
    case LineAction::Estop:
      io_.estop();
      return false;  // only reached in tests: hardware ESTOP never returns
    case LineAction::Stop:
    case LineAction::Preempt:
      if (waiting) {
        strcpy(pending_, line);
        pendingOrigin_ = origin;
        hasPending_ = true;
        return false;
      }
      if (action == LineAction::Stop) {
        io_.cleanup();
      } else {
        io_.dispatch(line, origin);
      }
      return true;
    case LineAction::Inline:
      io_.dispatch(line, origin);
      return true;
    case LineAction::Ignore:
      return true;
  }
  return true;
}

void CommandRunner::poll() {
  runInterrupting();

  char line[LineReader::kMaxLine + 1];
  uint8_t origin;
  while (nextInput(line, origin)) {
    take(line, origin, false);
    runInterrupting();
  }
}

bool CommandRunner::wait(unsigned long ms) {
  if (hasPending_) return false;

  const unsigned long start = io_.now();
  // 32-bit like millis() on the ESP32, so the subtraction survives its wrap.
  while ((uint32_t)(io_.now() - start) < ms) {
    char line[LineReader::kMaxLine + 1];
    uint8_t origin;
    while (nextInput(line, origin)) {
      if (!take(line, origin, true)) return false;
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
    const uint8_t origin = pendingOrigin_;
    hasPending_ = false;

    io_.cleanup();
    if (classify(line, origin) == LineAction::Stop) continue;
    io_.dispatch(line, origin);
  }
}
