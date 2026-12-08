#include "logic/line_reader.h"

bool LineReader::feed(char c) {
  if (c == '\n' || c == '\r') {
    const bool complete = len_ > 0 && !overflow_;
    buf_[complete ? len_ : 0] = '\0';
    len_ = 0;
    overflow_ = false;
    return complete;
  }
  if (len_ < kMaxLine) {
    buf_[len_++] = c;
  } else {
    overflow_ = true;
  }
  return false;
}
