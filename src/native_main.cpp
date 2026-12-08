// native_main.cpp — lets `pio run -e native` (or "Build" with the native env
// selected in the IDE) link. The native env only exists to unit-test
// src/logic/ with `pio test -e native`, which brings its own main(); a plain
// native build has nothing else to run. Empty on the ESP32 (ARDUINO) and in
// test builds (PIO_UNIT_TESTING).
#if !defined(ARDUINO) && !defined(PIO_UNIT_TESTING)
#include <stdio.h>

int main() {
  puts("Nothing to run natively: use `pio test -e native` for the unit tests.");
  return 0;
}
#endif
