#include "estop.h"
#include <string.h>
#include "config.h"
#include "bus.h"
#include "maestro.h"
#include "serial_commands.h"
#include "capi.h"
#include "wcb_mesh.h"
#include "logic/capi_link.h"

void softReset() { ESP.restart(); }

static bool estopLatch = false;

bool estopLatched() { return estopLatch; }

void performEStop() {
  DEBUG_PRINT_LN(F("!!! ESTOP - releasing all servos !!!"));

  // Set Target 0 tells the Maestro to stop sending pulses on that channel
  // entirely — the servo goes limp/unpowered rather than being held in
  // place. No need to read back position or fight the Maestro's own
  // interpolation; this is just its normal "channel off" behavior.
  estopLatch = true; // CAPI MOVE and HOME now get ERR stopped
  for (uint8_t i = 0; i < NBR_SERVOS; i++) {
    releaseServo(i); // Set Target 0, and CAPI reports the servo idle
  }

  digitalWrite(STATUS_LED, HIGH); // solid on = estopped; send RESET to clear

  // Same line reader as everything else, so a line already partly read
  // isn't lost; only BD:RESET gets out of here. CAPI keeps answering, on
  // UART0 and the mesh, so a controller still sees the board: reads, RELAX
  // and SET work, and MOVE and HOME are refused with "stopped". Nothing else
  // runs, so nothing moves.
  LineReader& reader = commandRunner().reader();
  char line[LineReader::kMaxLine + 1];
  uint8_t sender;
  while (true) {
    if (COMMAND_SERIAL.available() && reader.feed((char)COMMAND_SERIAL.read())) {
      if (strcmp(reader.line(), "BD:RESET") == 0) softReset();
      if (CapiLink::isCapi(reader.line())) {
        strcpy(line, reader.line());
        capiHandle(line, kSerialOrigin);
      }
    }
    while (takeMeshCapiLine(line, sender)) capiHandle(line, sender);
    updateWCBMesh();
    capiPoll();
  }
}

bool waitTime(unsigned long duration) {
  return commandRunner().wait(duration);
}
