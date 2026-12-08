// line_reader.h — assembles serial bytes into command lines. Hardware-free
// (no Arduino), so it is compiled and tested natively.
//
// The firmware keeps exactly one of these (inside CommandRunner) and feeds
// it from both the idle loop and the blocking waits sequences spend their
// time in. A line that starts arriving during a sequence and finishes after
// it therefore comes out whole, instead of being split between two readers.
#pragma once

#include <stddef.h>

class LineReader {
 public:
  // Longest line kept. The longest BD: command is 14 characters
  // ("BD:BATTLEALARM", "BD:CBIDATADOOR"); this leaves room for CB/DP
  // values, Marcduino commands and the dome's status lines.
  static const size_t kMaxLine = 63;

  // Feeds one byte. Returns true when the byte ends a line ('\r' or '\n');
  // line() then holds that line until the next feed(). Empty lines are
  // skipped, and a line longer than kMaxLine is dropped whole rather than
  // dispatched cut short.
  bool feed(char c);

  const char* line() const { return buf_; }

 private:
  char buf_[kMaxLine + 1] = {};
  size_t len_ = 0;
  bool overflow_ = false;
};
