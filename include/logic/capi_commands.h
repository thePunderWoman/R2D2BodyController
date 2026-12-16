// capi_commands.h — the commands a CAPI client can pick from (CMD,LIST?).
// Hardware-free (no Arduino); the firmware supplies its BD: command table.
//
// Order, which is also each command's stable index: BD:STOP, BD:ESTOP,
// BD:WIFI0, BD:WIFI1, then the BD: table in its own order, then the Marcduino
// panel commands (:OP00-:OP06, :CL00-:CL06, :SE00, :SE01). Adding a BD:
// command shifts the Marcduino ones; the client re-reads the list when the
// firmware changes, so that's fine.
#pragma once

#include <stddef.h>

#include <capabilities/board.h>

class BodyCommands : public capabilities::CommandHandler {
 public:
  // The BD: table: how many, and each one's name (without "BD:") and
  // description.
  BodyCommands(size_t (*count)(), const char* (*name)(size_t), const char* (*description)(size_t))
      : count_(count), name_(name), description_(description) {}

  uint8_t commandCount() override;
  void commandRecord(uint8_t index, capabilities::CommandRecord& record,
                     capabilities::Span& description) override;

 private:
  size_t tableCount() const;

  size_t (*count_)();
  const char* (*name_)(size_t);
  const char* (*description_)(size_t);
  char command_[capabilities::kMaxCommandLength + 1] = {};
  char text_[capabilities::kMaxDescriptionLength + 1] = {};
};
