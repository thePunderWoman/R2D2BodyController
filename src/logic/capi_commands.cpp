#include "logic/capi_commands.h"

#include <stdio.h>
#include <string.h>

using capabilities::CommandRecord;
using capabilities::Span;

namespace {

struct Fixed {
  const char* command;
  const char* description;
};

const Fixed kBefore[] = {
  {"BD:STOP", "Stop whatever the body is doing: sequence, sound, lights; close every door and arm"},
  {"BD:ESTOP", "Emergency stop: every servo goes limp until BD:RESET or a power cycle"},
  {"BD:WIFI0", "Wi-Fi off: the update page and the WCB mesh"},
  {"BD:WIFI1", "Wi-Fi on: the update page"},
};
const size_t kBeforeCount = sizeof(kBefore) / sizeof(kBefore[0]);

// Marcduino body panel numbers, as serial_commands.cpp handles them.
const char* const kPanels[] = {
  "all doors and arms", "the top utility arm", "the bottom utility arm", "the left door",
  "the right door",     "the CBI door",        "the data panel door",
};
const size_t kPanelCount = sizeof(kPanels) / sizeof(kPanels[0]);

const Fixed kSequences[] = {
  {":SE00", "Close all doors and arms"},
  {":SE01", "Scream sequence"},
};
const size_t kSequenceCount = sizeof(kSequences) / sizeof(kSequences[0]);

const size_t kAfterCount = 2 * kPanelCount + kSequenceCount;

}  // namespace

size_t BodyCommands::tableCount() const {
  const size_t max = capabilities::kMaxIndex + 1 - kBeforeCount - kAfterCount;
  const size_t n = count_();
  return n > max ? max : n;
}

uint8_t BodyCommands::commandCount() {
  return (uint8_t)(kBeforeCount + tableCount() + kAfterCount);
}

static Span copy(char* dest, size_t size, const char* text) {
  snprintf(dest, size, "%s", text);
  return Span::of(dest);
}

void BodyCommands::commandRecord(uint8_t index, CommandRecord& record, Span& description) {
  record.hasDuration = false;
  record.durationMs = 0;
  size_t i = index;

  if (i < kBeforeCount) {
    record.command = Span::of(kBefore[i].command);
    description = Span::of(kBefore[i].description);
    return;
  }
  i -= kBeforeCount;

  const size_t table = tableCount();
  if (i < table) {
    snprintf(command_, sizeof(command_), "BD:%s", name_(i));
    record.command = Span::of(command_);
    description = copy(text_, sizeof(text_), description_(i));
    return;
  }
  i -= table;

  if (i < 2 * kPanelCount) {
    const bool open = i < kPanelCount;
    const size_t panel = open ? i : i - kPanelCount;
    snprintf(command_, sizeof(command_), ":%s%02u", open ? "OP" : "CL", (unsigned)panel);
    snprintf(text_, sizeof(text_), "%s %s", open ? "Open" : "Close", kPanels[panel]);
    record.command = Span::of(command_);
    description = Span::of(text_);
    return;
  }
  i -= 2 * kPanelCount;

  record.command = Span::of(kSequences[i].command);
  description = Span::of(kSequences[i].description);
}
