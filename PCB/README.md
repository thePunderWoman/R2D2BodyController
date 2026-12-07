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

**Headers** (from the schematic, and confirmed pin for pin against the clone's back
silkscreen in the listing photos):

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
| 4 | UART1 TX → Maestro RX (via U4, to 5 V) | floating | R5 10 kΩ pull-up holds it high, so the Maestro's RX idles while the C3 is in reset. |
| 5 | Maestro RST out (via U4, open drain) | floating | R6 10 kΩ pull-up keeps RST released while the C3 is in reset. |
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
- **Maestro port translated both ways (2026-12-07).** Pololu's Maestro user's guide (§5.b,
  `datasheets/Pololu-Maestro.txt`): TX "transmits non-inverted TTL (0–5 V) serial bytes", ERR "is
  driven high when the red LED is on", and the Maestro "is not guaranteed to read 3.3V as high on
  the RX pin, so you should boost 3.3V TTL serial signals to above 4V". Into the C3: an
  SN74LVC2G34 buffer on +3V3 (inputs to 5.5 V at any VCC, Ioff when unpowered). Out: an
  SN74LVC2G07 open-drain buffer; Maestro RX gets a 4.7 kΩ pull-up to +5V, and RST is only pulled
  low against the Maestro's internal pull-up, so its pull-up voltage doesn't matter. Both buffers
  are non-inverting: the firmware's pins and polarities are unchanged. Chosen over a resistor
  divider, whose margin against the C3's VIH (0.75 × VDD) and VDD + 0.3 V limits is under 0.1 V,
  and over auto-direction translators (TXS/TXB), which misbehave with pull-ups.
- **Serial grounds through PTCs (2026-12-07).** Each serial connector's GND reaches board GND
  through an MF-NSMF020X-2, as CAN_GND does and as on DroidPowerSense's UART, so a lost WAGO
  ground can't route another board's return through a JST signal cable.
- **Mounting holes and logos are KiCad board-only footprints**, not in the KDL (as on
  DroidPowerSense): they aren't purchasable parts, and the sync leaves them alone.
- **Sourcing for PCBWay (2026-12-07).** Parts chosen for Mouser and DigiKey stock: Vishay
  SS14-E3/61T rather than MDD's SS14, Murata GRM21BR61E106KA73L for the 10 µF (Samsung's
  CL21A106KAYNNNE is out at both), YAGEO resistors. The TI buffers' second source is Nexperia
  74LVC2G34GW / 74LVC2G07GW (same SC70-6 pinout; Nexperia's site refused the datasheet download,
  so their pages are not checked).
- **SC70-6 footprint.** KiCad's `SOT-363_SC-70-6` (pads 1.025 × 0.35 mm, rows 1.675 mm apart)
  against TI's DCK0006A example layout (0.9 × 0.4 mm, 1.3 mm apart): same 0.65 mm pitch and pin 1
  corner, longer toes and heels, covering the whole lead. Kept.

## Circuit

| Block | Parts | Notes |
|---|---|---|
| 5 V in | J1 (WAGO 2601-1102), D1 (SS14-E3/61T), C1 10 µF | Pin 1 +5V, pin 2 GND. D1: reverse polarity, and blocks USB VBUS from back-feeding the WAGO supply. |
| MCU | U1 (ESP32-C3 SuperMini) on J7/J8 (PPPC081LFBN-RC) | +3V3 for the rest of the board comes from the module's LDO. |
| CAN | U2 (SN65HVD230DR), C2 100 nF, J2/J3 (JST-XH 3), F1, R1 120 Ω + J4 (TERM) + SH1 | As WirelessCAN. RS to GND: high-speed mode; Vref unused. Fit SH1 on bus-end boards only. |
| WCB serial | J5 (JST-XH 3), F2 | 1 GND, 2 RX (WCB TX in), 3 TX. Direct 3.3 V. |
| Maestro | J6 (JST-XH 5), F3, U3 (SN74LVC2G34) + C3, U4 (SN74LVC2G07) + C4, R2/R3 100 kΩ, R4 4.7 kΩ, R5/R6 10 kΩ | 1 GND, 2 RX (Maestro TX in), 3 TX (to Maestro RX), 4 RST, 5 ERR. R2 holds Maestro TX idle-high and R3 ERR low when unplugged; R4 is the Maestro RX pull-up to +5V; R5/R6 hold GPIO4/5 high while the C3 is in reset. |

Pin 2/3 naming is from this board's side: the other board's TX goes to pin 2.

### DC operating points

| Node | Range | Limit (source) | OK |
|---|---|---|---|
| +5V_IN | 4.75-5.25 V (stated input) | SS14 VRRM 40 V | ✓ |
| +5V | 4.25-5.25 V: +5V_IN less D1 (≤ 0.50 V at 1 A, Vishay), or USB VBUS ≤ 5.25 V | SuperMini 5V pin: BAT60J then ME6211 (VIN ≤ 6 V) | ✓; the module's minimum input isn't documented (assumed 4.0 V) |
| +3V3 | 3.2-3.4 V assumed (ME6211 ±2%, from memory) | SN65HVD230 3.0-3.6 V; LVC2Gxx 1.65-5.5 V | ✓ if the clone's LDO is in spec; measure on the bench |
| +3V3 added load | ≈ 18 mA: U2 17 mA max + U3/U4 ICC ≤ 10 µA each + pulls < 0.5 mA | ME6211 500 mA (from memory) | ✓ |
| MAE_RX_5V (to Maestro RX) | high = +5V via R4: ≥ 4.25 V; low ≤ 0.4 V (LVC2G07 VOL at 16 mA; R4 draws ≤ 1.1 mA) | Pololu: > 4 V for a reliable high | ✓, 0.25 V margin at the worst case (4.75 V in, D1 at 1 A) |
| MAE_RX_5V edges | 4.7 kΩ × ~100 pF (cable + Maestro input, assumed) → 10-90 % rise ≈ 1 µs | 8.7 µs bit at 115200 baud | ✓ (12 % of a bit) |
| MAE_RST_5V | Low ≤ 0.1 V when GPIO5 is low; released otherwise | Maestro internal pull-up | ✓ |
| MAE_TX_5V / MAE_ERR_5V into U3 | 0-5 V | U3 VIH 2.0 V, VIL 0.8 V, VI ≤ 5.5 V (VCC 3-3.6 V) | ✓; the Maestro's own VOH isn't documented, but any 5 V CMOS high clears 2.0 V |
| U3 outputs → GPIO3/6 | ≈ 0 / +3V3 at µA loads | C3 VIH 0.75 × VDD, VIL 0.25 × VDD | ✓ |
| GPIO4/5 → U4 inputs | C3 VOH ≥ 0.8 × VDD ≥ 2.56 V, VOL ≤ 0.1 × VDD ≤ 0.34 V | U4 VIH 2.0 V, VIL 0.8 V | ✓ |
| Maestro powered, carrier off | U3/U4 Ioff ≤ 10 µA; R2 feeds ≤ 50 µA from Maestro TX into the dead +3V3 | | ✓, no back-powering |
| R1 (termination) | 2 V dominant differential → 33 mW | 0805, 125 mW | ✓ |

## Bench checklist (first board)

1. Before ordering: print the board 1:1, push the sockets and SuperMini through, confirm the
   15.24 mm row spacing, the first-pin offset from the USB end, and that a USB-C cable plugs in
   without hitting anything.
2. Current-limited 5 V on the WAGO, no module fitted: check +5V and the polarity at J1.
3. Fit the SuperMini. USB alone: the 5V pin should read about USB VBUS (the module's 5V pin is
   VBUS). WAGO and USB together: no current back into the WAGO supply. Measure +3V3 with the Wi-Fi
   AP up and CAN transmitting.
4. Maestro: scope J6 pin 3 for a high of at least 4 V and clean edges at 115200 baud; `BD:MRESET`
   resets the Maestro; ERR reads high when the Maestro flags an error; servo commands work.
5. Reset or reflash the C3 with the Maestro running: the Maestro must not reset or move servos.
6. CAN: talk to another PunderWorks node, with and without SH1 fitted.

## Layout

`scripts/pcb/place_v1.py` made the starting layout (2026-12-07): 54 x 44 mm, two layers, a GND
pour on each side, M3 holes in the corners (board-only footprints).

- Top edge: J6 (Maestro) and J5 (WCB), with the Maestro translation (U3, U4 and their pulls)
  just inside and each port's GND PTC beside it.
- Right side: the SuperMini (U1) on its sockets, USB toward the board centre and the ceramic
  antenna 1 mm inside the right edge, over a copper keep-out. USB access isn't needed: firmware
  updates go over Wi-Fi (and CAN later), and the module unplugs.
- Bottom edge: J1 (WAGO, wires in from the bottom edge) with D1 and C1, J2/J3 (CAN) with U2,
  F1, R1 and the TERM jumper (J4).

Low parts may sit under the SuperMini (it stands about 11 mm up on its sockets); its courtyard
covers only the socket strips. Parts will be moved by hand from here: once routing starts, don't
rerun the script.

Open DRC items at this stage: everything unrouted (42 unconnected pads, 2 starved thermals), and
component references overlapping pads and each other in the 0603 cluster, to tidy by hand.
