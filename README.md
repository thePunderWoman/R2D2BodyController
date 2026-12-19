# Body Controller

ESP32 firmware for the R2-D2 body controller. Runs the servo-driven doors and
utility arm sequences and the audio/vocalizer integration, and acts as a thin
serial router between the WCB, a Pololu Mini Maestro 12 (servos), and the
RGB-DPL panel controller (lights) — both of which are separate boards this
firmware talks to over serial rather than drives directly.

## Hardware

- **Microcontroller:** ESP32-C3 SuperMini (`nologo_esp32c3_super_mini`)
- **Servos (6):** Left door, right door, top utility arm, bottom utility arm, CBI door, data panel door — driven by a Pololu Mini Maestro 12 over UART1 (Compact Protocol), not by this board's own GPIOs
- **Lights:** [RGB-DPL](https://github.com/thePunderWoman/RGB-DPL-Firmware), a separate ESP32-S3 board driving WS2811/WS2812 panels — controlled via plain-text serial commands forwarded over UART0
- **Audio:** HCR Vocalizer (external Teensy 4.1 + Audio Shield), owned by a WCB running its native HCR mode (`?HCR,PORT,Sx:baud`, firmware 6.1.0+). Commands are wrapped as `;H,RAW,<frame>` and unicast to `WCB_HCR_TARGET_WCB` over the WCB mesh, falling back to UART0. Put the HCR on WCB S1/S2 (hardware UARTs); S3–S5 are bit-banged 9600 baud and corrupt HCR traffic.
- **Communication:**
  - UART0 — WCB commands in, HCR vocalizer commands out, RGB-DPL panel commands out (one shared trunk)
  - UART1 — Pololu Maestro Compact Protocol
  - Maestro RST (hard reset, ESP32 → Maestro) and ERR (error flag, Maestro → ESP32) lines, wired for recovery/diagnostics — see `BD:MRESET` below
  - WiFi (self-hosted AP) — wireless firmware updates, see below

Voltage monitoring and LED-matrix driving that used to live on this board
have moved to RGB-DPL, which has its own onboard voltage monitor.

## Project Structure

```
src/
  BodyController.ino           setup()/loop() only — everything else lives in its own file below
  bus.cpp                      WCB serial trunk (UART0) + sendBusCommand()
  maestro.cpp                  Pololu Maestro servo driver (Compact Protocol)
  vocalizer.cpp                HCR Vocalizer play*()/emote wrappers
  doors.cpp                    Door/utility-arm open-close toggles + their shared state
  sequences.cpp                Performance sequences (audio + panel lights + periscope + servos)
  estop.cpp                    ESTOP + waitTime() (the interruptible blocking delay)
  serial_commands.cpp          Serial command dispatch table + the CommandRunner's hardware adapter
  logic/                       Hardware-free logic, unit-tested natively (see Building):
    line_reader.cpp              the one serial line reader
    command_runner.cpp           line classification + "newest command wins" preemption
    body_pose.cpp                door/arm flags, all-panels moves, abort cleanup
    arm_trigger.cpp              utility-arm trigger (TOPARMPCT/BOTARMPCT/UARMSPCT) state and math
    servo_settings.cpp           servo calibration table: ends, speed, label, group; NVS blob
    capi_link.cpp                CAPI paths (UART0 / mesh), roll-call delay, paced replies
    capi_servos.cpp              CAPI SERVO capability
    capi_commands.cpp            CAPI CMD capability (the command list)
  web_page.cpp                 Wireless (OTA) firmware update page + WiFi AP/WebServer setup
  servo_config.cpp             Live servo calibration (defaults from config.h), kept in NVS
  capi.cpp                     CAPI answerer: wires the logic below to UART0, the mesh and the Maestro
include/
  config.h                     Pin assignments, servo defaults/speeds, firmware and CAPI identity (no code)
  bus.h, maestro.h, vocalizer.h, doors.h, sequences.h, estop.h,
  serial_commands.h, web_page.h    One header per src/*.cpp above
  logic/                       Headers for src/logic/
test/
  test_logic/                  Native unit tests (pio test -e native)
  test_capi/                   Native tests for CAPI and the servo table
scripts/
  build_info.py                Pre-build: the firmware id and date CAPI reports
lib/
  HumanCyborgRelationsAPI/     HCR Vocalizer audio + emotion API
```

Split out of a single ~1300-line `.ino` so each concern fits on a screen and
`doCommand()`'s dispatch table isn't buried at the bottom of a huge file.
PlatformIO compiles every `.cpp` under `src/` as its own translation unit and
adds `include/` to the header search path automatically — unlike the
classic single-`.ino` Arduino sketch, cross-file calls need an explicit
prototype in a header, which is why `config.h` and friends declare things as
`extern`/function prototypes rather than defining objects directly (that
pattern broke once headers were included from more than one `.cpp`).

## Building

This project uses [PlatformIO](https://platformio.org/). Target environment is `esp32-c3-supermini`.

```bash
pio run              # build
pio run -t upload    # upload over USB
pio test -e native   # unit tests, on this computer (no hardware)
```

The first flash after any partition-table change (e.g. pulling this repo
fresh) must be over USB. After that, firmware can be updated wirelessly:
connect to the board's WiFi AP (SSID/password in `config.h`) and browse to
`http://bodycontroller.local/`.

## Serial Command Interface

Three command styles arrive on UART0, all originating from the WCB:

**`BD:COMMAND\n`** — the main command set:

| Command | Description |
|---|---|
| `ESTOP` | Release every servo (goes limp/unpowered) and block forever (see below) |
| `STOP` | Stop whatever the body is doing: interrupt a running sequence, stop the sound, close every door and arm, put the panel lights back to normal (see "Newest command wins" below) |
| `WIFI` / `WIFI0` / `WIFI1` | Toggle / disable / enable the WiFi AP + OTA update server — starts **off** at boot to cut RF noise; turn it on via `BD:WIFI1` or CAPI `WIFIAP,ON` when updating firmware. Stopping the AP leaves the WCB mesh running. Matches the `#APWIFI[0\|1]` / `#PWIFI[0\|1]` convention on AstroPixelsPlus and the Periscope |
| `RESET` | Close all doors/arms, reset vocalizer |
| `MRESET` | Hard-reset just the Maestro's own microcontroller (RST line) — for when it's stopped responding to serial entirely and a normal `RESET` can't reach it |
| `OPENALL` | Open all doors and utility arms |
| `DOORS` | Toggle all four doors |
| `UARMS` | Toggle both utility arms |
| `TOPARM` / `BOTARM` | Toggle individual utility arms |
| `TOPARMPCT<n>` / `BOTARMPCT<n>` / `UARMSPCT<n>` | Move the top / bottom / both utility arms to `n` percent open (0–100), for an analog trigger (see "Utility-arm trigger" below) |
| `LDOOR` / `RDOOR` | Toggle left/right front doors |
| `CBIDOOR` / `DATADOOR` | Toggle CBI / Data Panel doors |
| `CBIDATADOOR` | Toggle CBI and Data Panel doors together |
| `LEIA` | Play the short Leia message |
| `LEIAFULL` | Play the full Leia message (about 40 s) |
| `VADER` | Play Imperial March sequence |
| `ROCKMARCH` | Play rock march audio |
| `THEME` | Play Star Wars theme sequence |
| `BATTLEALARM` | Play battle alarm audio |
| `CLONES` | Play Clones audio |
| `DUEL` | Play duel audio |
| `LUKEJABBA` | Play Luke/Jabba audio |
| `THRONE` | Play throne room audio |
| `CANTINA` | Play Cantina Band sequence |
| `SCREAM` | Dramatic scream sequence (servos + panel lights + audio) |
| `HELLO` | Play hello audio |
| `ALARM` | Play Imperial alarm audio |
| `HEART` | Heartbeat sequence (CBI door thumps + panel lights + audio) |
| `DISCO` | Play disco audio |
| `FLUTTER` | Door flutter wave sequence |
| `OVERLOAD` | Overload/glitch sequence |

**`CB<val>` / `DP<val>`** — legacy Marcduino-style panel light commands from
the WCB, forwarded to RGB-DPL (see `sendBusCommand()` in the .ino).

**`:OP<nn>` / `:CL<nn>` / `:SE<nn>`** — Marcduino-style panel open/close/sequence
commands (`nn` = panel number, see `doMarcduinoOpen()`/`doMarcduinoClose()`).

### Panel light on/off

Every door/arm function that opens or closes the CBI or Data Panel doors
sends a `sendBusCommand()` on/off pair right before opening and right after
closing — direct port of what the old `CBI_SWITCH_PIN`/`DP_SWITCH_PIN`
relays did (power the physical matrices on/off), just via RGB-DPL's serial
command instead of a GPIO. Three pairs are available, matching what RGB-DPL
actually powers:

| Pair | Scope |
|---|---|
| `ALLON` / `ALLOFF` | Every panel (CBI + Data Panel together) — the true all-the-way-off; unlike `BRIGHTNESS 0`, which only dims to a minimum, this actually blacks out |
| `CBION` / `CBIOFF` | CBI matrix only |
| `DPON` / `DPOFF` | Data Panel (LDPL, strip E) only |

`resetServos()`, `openEverything()`, `Doors()`, `openCBI_DataDoor()`, the
Marcduino "all panels" case, and the performance sequences that touch both
zones (`Scream()`, `Flutter()`, `Cantina()`, `overload()`) use `ALLON`/
`ALLOFF`. Functions that only touch one zone use the matching pair instead —
`openCBIDoor()`, the CB<val> legacy forwarding, and the Marcduino CBI case
use `CBION`/`CBIOFF`; `openDataDoor()`, DP<val> forwarding, and the Marcduino
Data Panel case use `DPON`/`DPOFF`; `heart()` (CBI-door-only thumps) uses
`CBION`/`CBIOFF`. This gives independent CBI-vs-Data-Panel control, matching
what the old two relays could do. Each performance sequence sends its
on/off pair exactly once, at the very start and very end, never inside a
repeated flap/thump loop, so rapid-fire door movement mid-sequence doesn't
spam the shared serial line.

RGB-DPL now boots dark by default on its own (its default boot profile
starts off), so this board no longer needs to defensively resend `ALLOFF`
a few seconds after power-on — the boot-time race that used to require that
workaround is resolved on the RGB-DPL side.

### Newest command wins

A new command interrupts a running body sequence instead of being dropped or
held until the sequence ends. While a sequence waits (`waitTime()`), each
complete line is handled as soon as it arrives:

| Line | Mid-sequence |
|---|---|
| `BD:ESTOP` | ESTOP at once, exactly as below; no cleanup |
| `BD:STOP` | Interrupts, then runs the abort cleanup and nothing else |
| any other `BD:` command in the table, `:OP`/`:CL`/`:SE`, a well-formed `BD:TOPARMPCT`/`BOTARMPCT`/`UARMSPCT` | Interrupts, runs the abort cleanup, then runs the new command |
| `CB<val>` / `DP<val>`, `BD:WIFI…` | Run in place; the sequence carries on |
| anything else (unknown `BD:` names, the dome's `dome=…` lines) | Ignored |

The interrupted sequence returns at its next step, so the new command starts
right away (within one loop pass), not when the old sequence would have
finished.

**Abort cleanup** (`stopEverything()`, also run by every `BD:STOP`, whether or
not a sequence is running):
- Panel lights back to normal: `SCHEME CLASSIC`, `PERSONALITY NORMAL`,
  `CBIMODE 0`, then `ALLOFF`.
- Every door and arm sent to closed (resetServos() speeds) and every flag set
  closed. It doesn't wait: a following command that moves the same servos
  just retargets them.
- `resetVocalizer()`: stops the WAV and turns muse back on.
- Status LED off.
- Periscope: `:PH` (home), but only if `VADER`, `DISCO` or `ALARM` started a
  periscope routine that may still be running (its `:PW` wait plus 10 s).
  `:PH` raises the periscope before lowering it, so it isn't sent otherwise.

All serial input goes through one line reader, so a line that starts arriving
during a sequence and finishes after it still arrives whole.

### Utility-arm trigger

`BD:TOPARMPCT<n>`, `BD:BOTARMPCT<n>` and `BD:UARMSPCT<n>` give an analog
trigger (Amidala streams one at about 20 Hz) direct control of the utility
arms, like the dome's `DM:PIEPCT` / `DM:WAVEPCT`. `n` is 1–3 decimal digits,
nothing else (no sign or spaces); above 100 clamps to 100, anything malformed
is ignored. 0 is the arm's `*_ARM_CLOSE` position, 100 its `*_ARM_OPEN`,
linear in between.

- Not a sequence. The command records the newest value and the arm moves to
  it at once (right after the serial poll that read it; a backlog of values
  moves straight to the newest). On an idle body nothing else happens: no
  cleanup, no lights, no sound.
- A running sequence is interrupted and cleaned up like any new command,
  once; the values that follow just move the arm.
- Each arm has one trigger value. `UARMSPCT` sets both arms; the newest
  command for an arm wins, whichever of the three it came from. Releasing one
  arm (0) leaves the other where it is.
- Moves run at `ARM_TRIGGER_SPEED` (`UTILITYARMSSPEED`, the toggles' speed).
  The Maestro moves at a fixed rate, so a full sweep takes as long as a
  normal arm open (~450 ms) and a small step a few milliseconds.
- An arm held above 0 stays powered (idle servo release skips it). At 0 it
  closes and is released once it has settled.
- The open flags follow the trigger (open above 0, `UARMS`'s both-open flag
  when both are), so a following `TOPARM` / `BOTARM` / `UARMS` toggle closes
  the arm instead of opening it again.
- Any other `BD:` command, `:OP`/`:CL`/`:SE`, `STOP` or `RESET` takes the arms
  back: unapplied values are dropped and the hold ends. The next trigger value
  takes over again. `ESTOP` blocks until reboot, so triggers do nothing then.

### ESTOP

`BD:ESTOP` (whether idle or mid-sequence) sets every servo's target to 0,
which tells the Maestro to stop pulsing those channels entirely — servos go
limp/unpowered rather than being held in place — then blocks forever.
While it blocks, CAPI keeps answering on UART0 and the mesh, so a controller
still sees the board: `SERVO,MOVE`, `SERVO,MOVES` and `SERVO,HOME` get `ERR ... stopped`,
while the roll call, `LIST?`, `SET`, `RELAX` and `SAVE` still work. Nothing
moves. The
only way out is power-cycling or sending `BD:RESET`, which reboots the board via
`ESP.restart()`.

### Idle servo release

Unlike VarSpeedServo/ReelTwo, the Maestro holds a channel under power
indefinitely once it reaches a commanded position — which causes an audible
hunting/buzz noise on a servo held stationary. `moveServo()` estimates each
move's completion time (same distance/speed math the Maestro uses
internally) and `releaseIdleServos()` — pumped from both `loop()` and
`waitTime()`, since sequences spend most of their time blocked in the
latter — releases (Set Target 0) any channel that's gone quiet since. A
channel still being actively re-commanded (e.g. mid-sequence) never hits
this, and neither does a utility arm a trigger is holding open (see above).
Tune the settle padding via `SERVO_RELEASE_MARGIN_MS` in `config.h`.

### Maestro error reporting

The Maestro's ERR line is polled every `loop()` (cheap digital read); when it
goes high, `maestroReportErrors()` fetches and decodes the error bitmask
(Get Errors, `0xA1`) and prints it to the debug console — rate-limited to
once/second so a persistent error can't flood the console or the shared
serial line. See `maestroReportErrors()` in `config.h` for the specific
error bits decoded.

## CAPI (capabilities)

The board answers the PunderWorks [CapabilitiesAPI](https://github.com/PunderWorks/CapabilitiesAPI)
(`CAPI,...` lines, protocol 1, library pinned at `v0.5.0`), so a controller such as Amidala can
find it, list and calibrate its servos, and list its commands. The spec is in that repo's `docs/`;
this section covers what is specific to this board.

- **Id and identity:** board id `BODY`, name, type and description in `config.h`
  (`CAPI_BOARD_*`). The firmware id is `FIRMWARE_VERSION` plus the git commit
  (`2.0.0+g3d811a2`), with `.dirty.<n>` added for a build with uncommitted changes, and the
  build date; `scripts/build_info.py` sets both on each build. The update page shows the same
  id. `config_rev` starts at a random value at boot.
- **Command prefix:** discovery declares `BD:` only. `:` (Marcduino) is AstroPixels', and the
  legacy `CB`/`DP` lines aren't for a controller to pick (`CAPI_COMMAND_PREFIXES` in `config.h`).
- **Capabilities:** `SERVO` (the six doors and arms), `CMD` (`BD:STOP`, `BD:ESTOP`,
  `BD:WIFI0`/`1`, every `BD:` command in the table, then `:OP00`–`:OP06`, `:CL00`–`:CL06`,
  `:SE00`, `:SE01`), `WIFIAP` v2 (`STATUS?`, `ON`, `OFF` for the OTA SoftAP — starts off at boot,
  runtime-only, coexists with the WCB ESP-NOW mesh on channel 1 without dropping the mesh on `OFF`),
  and the `OTA` flag.
- **Two paths.** Requests arrive on UART0 (through a WCB) and as WCB mesh unicasts; replies go
  back the way the request came. A roll call (`WHO?`) is taken from either path, and each nonce
  is answered once. The path whose copy arrived first becomes the active path, and every other
  request is taken only from it, so a late copy on the other path (a WCB that copies a mesh
  broadcast onto its serial port) can't undo a newer write.
- **Limits.** Requests are at most 63 characters on either path. A mesh reply is at most 179.
  A long reply (`CMD,LIST?` is about 110 lines) goes out a line at a time as the link takes it:
  every 10 ms on the mesh, and as UART0's 1 KB transmit buffer drains (about 5 s at 9600 baud
  for the full command list).
- **ESTOP.** While `BD:ESTOP` is latched, `MOVE`, `MOVES` and `HOME` are refused with `stopped`; every
  other request is still answered (see "ESTOP" above).
- **Newest command wins.** A well-formed `SERVO,MOVE`, `SERVO,MOVES` or `SERVO,HOME` interrupts a running
  sequence like a `BD:` command (abort cleanup, then the move). Every other request is answered
  at once, even mid-sequence.

### Servos

| n | Channel | Label | Group | Marcduino panel | Closed | Open |
|---|---|---|---|---|---|---|
| 0 | M0 | Left door | Body/Doors | 3 | 1500 | 2200 |
| 1 | M1 | Right door | Body/Doors | 4 | 2000 | 1430 |
| 2 | M2 | CBI door | Body/Doors | 5 | 1780 | 1100 |
| 3 | M3 | Data panel door | Body/Doors | 6 | 1950 | 950 |
| 4 | M4 | Bottom utility arm | Body/Arms | 2 | 1800 | 750 |
| 5 | M5 | Top utility arm | Body/Arms | 1 | 1780 | 650 |

These are the firmware defaults. `legacy_mask` is `1 << panel` for the Marcduino panel number.

- **Calibration lives on the board.** The closed and open ends are the servo's travel limits:
  `moveServo()` never goes past them, for any command. Every `BD:` command, Marcduino command and
  sequence reads its positions from the live calibration, and sequences that stop part-way use
  percentages of the travel (Flutter's half-open doors, Heart's lifts, Scream's arms). So a
  `SERVO,SET` applies everywhere at once. `SERVO,SAVE` writes the calibration to NVS (loaded at
  boot); `SERVO,RESET` restores the `config.h` defaults.
- **Safe range.** `SET CLOSED` / `SET OPEN` take 400–2600 µs; anything else gets `range`. Keep
  the Maestro's own per-channel limits (Maestro Control Center) as a backstop just outside the
  calibrated ends: the board can't read or set those.
- **Moves.** Every door and arm is a panel (flag `P`). `MOVE` to `0%` or `100%` runs its own close
  or open action, like its `BD:` command: the CBI/DP panel lights, the open flags (so a following
  toggle closes it) and the `BD:` speeds (doors open at 120 and close at 100, arms at 100). Any
  other move only moves the servo, at its `speed_ms`, which defaults to the time a `BD:` open
  takes. A request's `ms` overrides either. `MOVES` dispatches every masked servo in a single pass
  with one `OK` and one trigger cancel (then updates flags and lights for `0%`/`100%`). Because
  Pololu Maestro moves are constant-speed linear, non-linear easing tokens are accepted and executed
  linearly. `HOME` closes everything (lights off). `RELAX` stops
  the pulse. A CAPI move takes the arms back from the trigger, like any other command.
- **Acceleration.** `SET ACCEL` sends Maestro Set Acceleration before each move of that servo.
  Empty (the default) leaves the Maestro's own setting, or sets 0 (unlimited) if a value was sent
  since boot.
- **State.** `idle` once the idle release has stopped the pulse, `moving` until the move should
  have finished, `held` in between. The position is the last one sent; nothing is read back.

## Configuration

All tunable parameters are in [src/config.h](src/config.h):

- Servo calibration defaults (closed and open ends, in microseconds; the live values are set over CAPI) and Maestro Set Speed values (0–255, same scale as the old VarSpeedServo speeds — see the comment above `moveServo()` for why no conversion was needed)
- CAPI board id, name, type and description (`CAPI_BOARD_*`)
- UART0/UART1 pin assignments and baud rates
- WiFi AP SSID/password for wireless updates, and firmware version/board identity shown on the update page
- I2C address and peer device addresses (kept for reference/parity with sibling boards on the bus)
- `DEBUG` conditional compile flag (debug output goes out the native USB serial console, independent of UART0/UART1)
