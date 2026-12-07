# Body Controller — Hardware

A carrier board for the ESP32-C3 SuperMini that runs the body controller firmware. It adds the
PunderWorks CAN bus and gives power and both serial ports locking connectors.

The electrical design is Stackup KDL in [`stackup/`](stackup/) (`board.kdl`, plus the local parts in
`parts.kdl`). The KiCad board `BodyController.kicad_pcb` is synced from it through
`BodyController.stackup_sch`. Manufacturer datasheets are in [`datasheets/`](datasheets/), with their
source URLs and hashes in `datasheets/manifest.json`.

```sh
stackup check PCB/stackup/board.kdl --locked     # check the design
stackup bom PCB/stackup/board.kdl --locked -o bodycontroller-bom.csv
```

After changing the KDL, use **Sync PCB from stackup** in KiCad's PCB editor, or sync headless with
the board closed:

```sh
/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3 \
  <stackup checkout>/kicad-plugin/sync_headless.py PCB/BodyController.kicad_pcb
```

Commit the synced PCB with the KDL.

## Requirements

| Area | Requirement |
|---|---|
| MCU | ESP32-C3 SuperMini, plugged into two 1x8 2.54 mm female sockets so it can be swapped. Its USB-C stays the programming and console port. |
| Power | 5 V in on a through-hole WAGO 2601-1102 terminal, with reverse-polarity protection, to the SuperMini's 5V pin. No 5 V out on any connector. The CAN transceiver runs from the SuperMini's 3V3 pin. Plugging USB in while the board is powered must be safe (see the SuperMini section). |
| CAN | PunderWorks CAN standard (reference designs WirelessCAN, DroidCANBridge, DroidPowerSense v1): the C3's TWAI controller, classic CAN 2.0; two 3-pin JST-XH connectors (daisy-chain in/out), pinout `1 CAN_GND, 2 CANL, 3 CANH`, printed on the silkscreen; CAN_GND to board GND through a PTC; jumper-selectable 120 Ω termination; no power on the CAN connector. |
| Serial: WCB | UART0 (shared trunk: WCB commands in, HCR and RGB-DPL commands out). 3-pin JST-XH: GND, RX (into this board), TX (out). 3.3 V logic both ways. |
| Serial: Maestro | UART1 to a Pololu Mini Maestro 12 (Compact Protocol), plus its RST and ERR lines. 5-pin JST-XH: GND, RX, TX, RST, ERR. The Maestro's TX and ERR are 5 V outputs, so they are level-translated before reaching the C3 (see Decisions). |
| Assembly | Fabricated and SMD-assembled at PCBWay, top side only. Connectors, SuperMini sockets and the termination jumper are through-hole and hand-soldered. Parts sourced from Mouser and DigiKey first. |

## ESP32-C3 SuperMini

The board in use is a generic clone bought on Amazon: chip marked ESP32-C3 FN4, 22 x 18 mm per
the listing, two rows of 8 castellated 2.54 mm pins, USB-C on a short edge, RST and BOOT buttons.
Clones copy the Nologo reference design; its schematic is
`datasheets/ESP32-C3-SuperMini-schematic.png` (a third-party copy).

Not to be confused with the ESP32-S3 SuperMini (HW-747), which looks similar but has 9 pins
per side and different GPIOs; the firmware does not run on it.

Still to measure on the real board with calipers before drawing the socket footprint: the
centre-to-centre spacing of the two header rows (a listing photo suggests about 15.2-16 mm,
which can't settle whether it is the 15.24 mm DIP spacing), the distance from the USB end to the
first pin, and how far the USB-C receptacle overhangs the board.

**Headers** (from the schematic; the clone's silkscreen shows 5V, G, 3.3 at the USB end of one
row, 0 at its far end and 21 at the far end of the other, matching):

| Pos. from USB end | H2 (left row) | H1 (right row) |
|---|---|---|
| 1 | 5V (VBUS) | GPIO5 |
| 2 | GND | GPIO6 |
| 3 | 3V3 | GPIO7 |
| 4 | GPIO4 | GPIO8 |
| 5 | GPIO3 | GPIO9 |
| 6 | GPIO2 | GPIO10 |
| 7 | GPIO1 | GPIO20 |
| 8 | GPIO0 | GPIO21 |

**What's on the module** (schematic):
- **5V pin is USB VBUS, directly.** VBUS goes to a BAT60J Schottky (PD1) and then to VSYS,
  which feeds an ME6211 3.3 V LDO (PU1). The 5V header pin is on the VBUS side of PD1, so
  external 5 V on that pin is tied straight to the USB host's VBUS whenever USB is plugged in.
- GPIO8: 10 kΩ pull-up (UR10) and the blue LED from 3V3 through 5.1 kΩ (UR8), lit when
  GPIO8 is low.
- GPIO9: 10 kΩ pull-up (UR6) and the BOOT button (K1) to GND.
- EN: 10 kΩ pull-up (UR5), 100 nF (UC7) and the RESET button (K2).
- Red power LED on VSYS. GPIO2 has no pull.

## GPIO table

Pin assignments from the current firmware (`include/config.h`); reset states from the ESP32-C3
datasheet v2.5, Table 2-1 (`datasheets/ESP32-C3.pdf`; GPIO4-7 are MTMS/MTDI/MTCK/MTDO,
GPIO20/21 are U0RXD/U0TXD).

| GPIO | Use | At reset | Notes |
|---|---|---|---|
| 20 | UART0 RX ← WCB | — (IE, WPU after) | |
| 21 | UART0 TX → WCB | — (WPU after) | The ROM boot log goes out on U0TXD at power-up, as it does today. |
| 3 | UART1 RX ← Maestro TX | IE | Maestro TX is 0-5 V: level-translated. |
| 4 | UART1 TX → Maestro RX | floating | Floats until firmware starts UART1; a pull-up on the carrier would hold the Maestro's RX idle (to decide). |
| 5 | Maestro RST out | floating | The Maestro's internal pull-up holds RST high while the C3 is in reset. |
| 6 | Maestro ERR in | floating | ERR drives 5 V: level-translated. Idles low through the Maestro's LED. |
| 7 | CAN TX → transceiver D | floating | No strap role. SN65HVD230 D has an internal pull-up, so the bus stays recessive in reset. |
| 10 | CAN RX ← transceiver R | — (IE after) | No strap role. |
| 8 | on-board blue LED (strap) | IE | Pull-up on the module. `STATUS_LED`. |
| 9 | BOOT button (strap) | IE, WPU | Pull-up on the module. Unused on the carrier. |
| 0, 1, 2 | spare | | Not connected on the carrier. |

## Decisions

- **SuperMini on sockets, not a module on the board (2026-12-07).** Keeps the board simple
  and the controller swappable. SuperMini clones vary between vendors, so the footprint and
  pinout must be checked against the board actually used.
- **JST-XH for both serial ports (2026-12-07).** Polarized and latching, same family as the CAN
  ports and DroidPowerSense's UART.
- **WAGO input, no 5 V passthrough (2026-12-07).** The Maestro and WCB keep their own power;
  the serial connectors carry signals and GND only.
- **PCBWay fab and assembly (2026-12-07).** As on Amidala v2.
- **Level translation on Maestro TX and ERR (2026-12-07).** Pololu's Maestro user's guide
  (§5.b, `datasheets/Pololu-Maestro.txt`): "The TX line transmits non-inverted TTL (0–5 V)
  serial bytes", and ERR "is driven high when the red LED is on". Both would put 5 V on a
  3.3 V ESP32-C3 pin. The C3's 3.3 V TX drives the Maestro's RX directly; it does on the current
  bare SuperMini setup, but the guide gives no VIH figure to confirm the margin. The RST line is pulled high inside the Maestro; whether that pull-up goes to 5 V,
  and so whether RST needs an open-drain driver, is still to be checked.
