// command_runner.h — "newest command wins": reads command lines, runs them,
// and lets a new command interrupt a running sequence. Hardware-free (no
// Arduino); the firmware supplies the hardware through RunnerIO.
//
// Body sequences block inside waitTime(), which calls CommandRunner::wait().
// While waiting, every complete line is classified:
//   - BD:ESTOP       -> RunnerIO::estop() at once (never returns on hardware).
//   - a known BD:    -> the wait returns false, the sequence returns early,
//     command, BD:STOP  and as soon as it has unwound the runner calls
//     or :OP/:CL/:SE    RunnerIO::cleanup() and then dispatches the new line.
//                       The line is never held until the old sequence would
//                       have finished on its own (the 20c809f bug).
//   - CB/DP, BD:WIFI -> run in place; they never wait, so the sequence goes on.
//   - CAPI lines     -> RunnerIO::classifyCapi() decides (see logic/capi_link.h):
//                       MOVE and HOME preempt, other requests run inline, and
//                       lines for another board or the wrong path are ignored.
//   - anything else  -> ignored (unknown BD: names, the dome's dome=… lines).
// BD:STOP is the cleanup itself: it is never dispatched as a command.
//
// Lines come from UART0, through the one LineReader, and from other links
// (the WCB mesh) through RunnerIO::nextLine(). Each carries its origin:
// 0 for UART0, otherwise the mesh sender's WCB id. Only CAPI lines are taken
// from other links.
#pragma once

#include <stdint.h>

#include "logic/line_reader.h"

enum class LineAction {
  Ignore,   // not for us, or an unknown BD: name
  Estop,    // BD:ESTOP
  Stop,     // BD:STOP: cleanup only
  Preempt,  // a command that interrupts a running sequence
  Inline,   // runs immediately without interrupting (CB/DP, BD:WIFI)
};

// Classifies one complete line. isKnownBd says whether a BD: command name
// (prefix stripped, e.g. "CANTINA") is in the firmware's command table.
LineAction classifyLine(const char* line, bool (*isKnownBd)(const char* name));

class RunnerIO {
 public:
  virtual ~RunnerIO() {}
  virtual unsigned long now() = 0;
  virtual int readByte() = 0;                   // -1 when nothing is waiting
  virtual void idle() = 0;                      // background work while waiting
  // Runs a Preempt or Inline line; origin as above.
  virtual void dispatch(const char* line, uint8_t origin) = 0;
  virtual void estop() = 0;                     // never returns on hardware
  virtual void cleanup() = 0;                   // abortCleanup()

  // A complete line from another link, copied into line (LineReader::kMaxLine
  // + 1 bytes), or false when none is waiting.
  virtual bool nextLine(char* line, uint8_t& origin) {
    (void)line;
    (void)origin;
    return false;
  }
  // How to treat a CAPI line (one starting "CAPI,").
  virtual LineAction classifyCapi(const char* line, uint8_t origin) {
    (void)line;
    (void)origin;
    return LineAction::Ignore;
  }
};

class CommandRunner {
 public:
  CommandRunner(RunnerIO& io, bool (*isKnownBd)(const char* name))
      : io_(io), isKnownBd_(isKnownBd) {}

  // Called from loop(): runs every complete line waiting, and any line that
  // interrupted a sequence.
  void poll();

  // Blocking delay for sequences. Returns true once ms have passed, or false
  // as soon as a line interrupts the running command; the caller must then
  // return without issuing further moves. Returns false at once while an
  // interruption is waiting to be handled.
  bool wait(unsigned long ms);

  // The one line reader, shared with performEStop()'s wait for BD:RESET.
  LineReader& reader() { return reader_; }

 private:
  LineAction classify(const char* line, uint8_t origin);
  bool nextInput(char* line, uint8_t& origin);
  bool take(const char* line, uint8_t origin, bool waiting);
  void runInterrupting();

  RunnerIO& io_;
  bool (*isKnownBd_)(const char* name);
  LineReader reader_;
  char pending_[LineReader::kMaxLine + 1] = {};
  uint8_t pendingOrigin_ = 0;
  bool hasPending_ = false;
};
