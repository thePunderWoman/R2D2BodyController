#include "estop.h"
#include <string.h>
#include "config.h"
#include "bus.h"
#include "maestro.h"
#include "serial_commands.h"

void softReset() { ESP.restart(); }

void performEStop() {
  DEBUG_PRINT_LN(F("!!! ESTOP - releasing all servos !!!"));

  // Set Target 0 tells the Maestro to stop sending pulses on that channel
  // entirely — the servo goes limp/unpowered rather than being held in
  // place. No need to read back position or fight the Maestro's own
  // interpolation; this is just its normal "channel off" behavior.
  for (uint8_t i = 0; i < NBR_SERVOS; i++) {
    maestroSetTarget(i, 0);
  }

  digitalWrite(STATUS_LED, HIGH); // solid on = estopped; send RESET to clear

  // Same line reader as everything else, so a line already partly read
  // isn't lost; only BD:RESET gets out of here.
  LineReader& reader = commandRunner().reader();
  while (true) {
    if (COMMAND_SERIAL.available()) {
      if (reader.feed((char)COMMAND_SERIAL.read()) &&
          strcmp(reader.line(), "BD:RESET") == 0) {
        softReset();
      }
    }
  }
}

bool waitTime(unsigned long duration) {
  return commandRunner().wait(duration);
}
