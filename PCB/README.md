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
| Power | 5 V in on a through-hole WAGO 2601-1102 terminal, with reverse-polarity protection, to the SuperMini's 5V pin. No 5 V out on any connector. The CAN transceiver, buffers and the serial ports' 3V3 pins run from the SuperMini's 3V3 pin. Plugging USB in while the board is powered must be safe (see the SuperMini section). |
| CAN | PunderWorks CAN standard (reference designs WirelessCAN, DroidCANBridge, DroidPowerSense v1): the C3's TWAI controller, classic CAN 2.0; two 3-pin JST-XH connectors (daisy-chain in/out), pinout `1 CAN_GND, 2 CANL, 3 CANH`, printed on the silkscreen; CAN_GND to board GND through a PTC; jumper-selectable 120 Ω termination; no power on the CAN connector. |
| Serial | Two identical general-purpose ports, not tied to a device: Serial 1 on UART0 (the WCB today), Serial 2 on UART1 (the Maestro today). 4-pin JST-XH: `1 GND, 2 3V3, 3 RX (into this board), 4 TX (out)`. Each works with 3.3 V or 5 V devices: RX is 5 V tolerant, and TX swings to 3.3 V or 5 V, chosen per port with a jumper. The 3V3 pin is for small loads (≤ 50 mA per port). |
| Assembly | Fabricated and SMD-assembled at PCBWay, top side only. Connectors, SuperMini sockets and the termination jumper are through-hole and hand-soldered. Parts sourced from Mouser and DigiKey first. |

## ESP32-C3 SuperMini

The board in use is a generic clone bought on Amazon: chip marked ESP32-C3 FN4, 22 x 18 mm per
the listing, two rows of 8 castellated 2.54 mm pins, USB-C on a short edge, RST and BOOT buttons.
Clones copy the Nologo reference design; its schematic is
`datasheets/ESP32-C3-SuperMini-schematic.png` (a third-party copy).

Not to be confused with the ESP32-S3 SuperMini (HW-747), which looks similar but has 9 pins
per side and different GPIOs; the firmware does not run on it.

Header rows 15.24 mm apart at 2.54 mm pitch, the standard SuperMini dimensions (2026-12-07). The
first pin's distance from the USB end (about 1.4 mm) is from a listing photo: confirm with a 1:1
print before ordering (bench checklist item 1).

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
| 20 | UART0 RX ← Serial 1 RX (via U3) | — (IE, WPU after) | |
| 21 | UART0 TX → Serial 1 TX (via U4) | floating (WPU after) | R4 10 kΩ pull-up holds it idle while the C3 is in reset. The ROM boot log goes out on U0TXD at power-up, as it does today. |
| 3 | UART1 RX ← Serial 2 RX (via U3) | IE | |
| 4 | UART1 TX → Serial 2 TX (via U4) | floating | R5 10 kΩ pull-up holds it idle while the C3 is in reset. |
| 7 | CAN TX → transceiver D | floating | No strap role. SN65HVD230 D has an internal pull-up, so the bus stays recessive in reset. |
| 10 | CAN RX ← transceiver R | — (IE after) | No strap role. |
| 8 | on-board blue LED (strap) | IE | Pull-up on the module. `STATUS_LED`. |
| 9 | BOOT button (strap) | IE, WPU | Pull-up on the module. Unused on the carrier. |
| 0, 1, 2, 5, 6 | spare | | Not connected on the carrier. GPIO5/6 were the Maestro RST/ERR lines (unused): `MAESTRO_RST_PIN`/`MAESTRO_ERR_PIN` in `config.h` now go nowhere. |

## Decisions

- **SuperMini on sockets, not a module on the board (2026-12-07).** Keeps the board simple
  and the controller swappable. SuperMini clones vary between vendors, so the footprint and
  pinout must be checked against the board actually used.
- **Two generic 4-pin serial ports, not device-specific ones (2026-12-07).** JST-XH 4
  (`GND, 3V3, RX, TX`), latching and the same family as the CAN connectors. The Maestro's RST and
  ERR lines are dropped: they aren't used. Replaces an earlier 3-pin WCB port and 5-pin Maestro
  port.
- **The carrier never drives the module's 5V pin (2026-12-07).** That pin is USB VBUS: driving it
  back-feeds a computer on USB, and you test with USB while the droid's batteries are in. U5
  (AP7361C, 1 A, from the Stackup library) powers the module through its 3V3 pin, and +5V is a
  diode-OR of the WAGO and VBUS (D1, D2), so USB alone still powers the whole board, U5's input
  never falls below its output, and +5V stays ≥ 4.25 V for the 5 V TX level. A series diode on the
  5V pin alone was rejected: it only narrows the voltage race with the host, and starves the
  module's own regulator. `scripts/spice/usb_power_sim.py` checks every supply order.
- **WAGO input, no 5 V passthrough (2026-12-07).** Devices on the serial ports keep their own
  5 V power; each port's 3V3 pin is only for small loads.
- **PCBWay fab and assembly (2026-12-07).** As on Amidala v2.
- **Serial ports 5 V safe both ways, TX level by jumper (2026-12-07).** Pololu's Maestro user's
  guide (§5.b, `datasheets/Pololu-Maestro.txt`) shows why a generic port needs it: the Maestro's
  TX "transmits non-inverted TTL (0–5 V) serial bytes", and it "is not guaranteed to read 3.3V as
  high on the RX pin, so you should boost 3.3V TTL serial signals to above 4V". RX: an SN74LVC2G34
  on +3V3 buffers both ports (inputs to 5.5 V at any VCC, Ioff when unpowered). TX: an
  SN74LVC2G07 open-drain buffer, each output pulled up through 4.7 kΩ to its port's VIO, a
  3-pin jumper choosing +3V3 or +5V (DroidCANBridge's J_VIO pattern). Both buffers are
  non-inverting, so the firmware's UART pins are unchanged. Chosen over a resistor divider,
  whose margin against the C3's VIH (0.75 × VDD) and VDD + 0.3 V limits is under 0.1 V, and over
  auto-direction translators (TXS/TXB), which misbehave with pull-ups.
- **Serial GND and 3V3 through PTCs (2026-12-07).** Each serial connector's GND reaches board GND
  through an MF-NSMF020X-2, as CAN_GND does and as on DroidPowerSense's UART, so a lost WAGO
  ground can't route another board's return through a JST signal cable. Each 3V3 pin has its own,
  so a shorted cable trips the PTC instead of pulling down the SuperMini's 3.3 V.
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
| 5 V in | J1 (WAGO 2601-1102), D1 and D2 (SS14-E3/61T), C1 10 µF | Pin 1 +5V, pin 2 GND. +5V is a diode-OR of the WAGO (D1, which also blocks reverse polarity) and the module's USB VBUS (D2). D1 keeps USB out of the WAGO supply; D2 keeps the carrier off VBUS. |
| 3.3 V | U5 (AP7361C-33Y5-13), C5/C6 10 µF | +3V3 for the module (through its 3V3 pin) and the whole carrier. |
| MCU | U1 (ESP32-C3 SuperMini) on J9/J10 (PPPC081LFBN-RC) | Powered through its 3V3 pin from U5. Its 5V pin (USB VBUS) only feeds D2. With USB plugged in, its own ME6211 shares +3V3 with U5. |
| CAN | U2 (SN65HVD230DR), C2 100 nF, J2/J3 (JST-XH 3), F1, R1 120 Ω + J4 (TERM) + SH1 | As WirelessCAN. RS to GND: high-speed mode; Vref unused. Fit SH1 on bus-end boards only. |
| Serial ports | J5 (Serial 1), J6 (Serial 2) (JST-XH 4); F2/F3 (GND), F4/F5 (3V3); U3 (SN74LVC2G34) + C3; U4 (SN74LVC2G07) + C4; R2/R3 100 kΩ; R4/R5 10 kΩ; R6/R7 4.7 kΩ; J7/J8 (VIO) + SH2/SH3 | 1 GND, 2 3V3, 3 RX (in), 4 TX (out). U3 buffers both RX lines; U4 drives both TX lines open-drain. R2/R3 hold an unplugged RX idle-high; R4/R5 hold GPIO21/GPIO4 high while the C3 is in reset; R6/R7 pull each TX up to its VIO. VIO jumpers: shunt on 1-2 = 3.3 V, 2-3 = 5 V. **A shunt must be fitted**, or that port's TX can't drive high. For the Maestro, use 5 V. |

Pin 3/4 naming is from this board's side: the other device's TX goes to pin 3.

### DC operating points

| Node | Range | Limit (source) | OK |
|---|---|---|---|
| +5V_IN | 4.75-5.25 V (stated input) | SS14 VRRM 40 V | ✓ |
| +5V | 4.25-5.25 V: +5V_IN or USB VBUS (4.75-5.25 V) less a diode (≤ 0.50 V at 1 A, Vishay) | U5 VIN 2.2-6.0 V (AP7361C p. 1); VIO 5 V position | ✓ |
| U5 headroom | +5V ≥ 4.25 V against 3.3 V + dropout (360 mV typ at 1 A, AP7361C p. 1) | | ✓, ≥ 0.5 V spare |
| U5 heat | (5.0 - 3.3) V × ~0.2 A average ≈ 0.34 W; 0.6 W only during radio peaks | SOT89-5 800 mW at 25 °C (AP7361C p. 4); θJA 150 °C/W on the minimum pad (p. 6) → ≈ 50 °C rise | ✓; the tab is solid to the top GND pour, C5/C6 have GND vias. See Accepted risks for the tab land |
| +3V3 | 3.27-3.33 V (U5 ±1 %, AP7361C p. 1) | ESP32-C3 VDD 3.0-3.6 V (Table 5-2); SN65HVD230 3.0-3.6 V; LVC2Gxx 1.65-5.5 V | ✓ |
| ME6211 OUT − IN, carrier powering the module | ≈ 0.45 V (simulated): its input rests on its own body diode, ≈ 40 µA | ME6211 abs. max VOUT ≤ VIN + 0.3 V (p. 5) | Exceeded at µA current; see Accepted risks |
| +3V3 load | the C3's ≤ 350 mA radio peaks + ≈ 18 mA (U2 17 mA max, U3/U4 ICC ≤ 10 µA each, pulls < 1 mA) + the serial ports' 3V3 pins | U5 1 A (current limit ≥ 1.1 A, AP7361C p. 5) | ✓ with ≤ 50 mA per port |
| Serial 3V3 pin | +3V3 less F4/F5: 0.60-3.3 Ω (Rmin to R1max, Bourns p. 1) → ≤ 0.17 V at 50 mA | 3.3 V devices | ✓ ≥ 3.03 V at 50 mA |
| TX out, VIO = 5 V | high = +5V via 4.7 kΩ: ≥ 4.25 V; low ≤ 0.4 V (LVC2G07 VOL at 16 mA; ≤ 1.1 mA here) | Maestro: > 4 V for a reliable high (Pololu) | ✓, 0.25 V margin at the worst case (4.75 V in, D1 at 1 A) |
| TX out, VIO = 3.3 V | high = +3V3 (3.2-3.4 V); low as above | 3.3 V devices (WCB) | ✓ |
| TX edges | 4.7 kΩ × ~100 pF (cable + input, assumed) → 10-90 % rise ≈ 1 µs | 8.7 µs bit at 115200 baud | ✓ (12 % of a bit) |
| RX in (U3 inputs) | 0-3.3 V or 0-5 V | U3 VIH 2.0 V, VIL 0.8 V, VI ≤ 5.5 V (VCC 3-3.6 V) | ✓ for 3.3 V and 5 V devices |
| U3 outputs → GPIO20/3 | ≈ 0 / +3V3 at µA loads | C3 VIH 0.75 × VDD, VIL 0.25 × VDD | ✓ |
| GPIO21/4 → U4 inputs | C3 VOH ≥ 0.8 × VDD ≥ 2.56 V, VOL ≤ 0.1 × VDD ≤ 0.34 V | U4 VIH 2.0 V, VIL 0.8 V | ✓ |
| Device powered, carrier off | U3/U4 Ioff ≤ 10 µA; R2/R3 feed ≤ 50 µA from a 5 V TX into the dead +3V3 | | ✓, no back-powering |
| R1 (termination) | 2 V dominant differential → 33 mW | 0805, 125 mW | ✓ |

## Bench checklist (first board)

1. Before ordering: print the board 1:1, push the sockets and SuperMini through, confirm the
   15.24 mm row spacing, the first-pin offset from the USB end, and that a USB-C cable plugs in
   without hitting anything.
2. Current-limited 5 V on the WAGO, no module fitted: check +5V, the polarity at J1, +3V3 at
   U5/C6 about 3.3 V, and the idle current (U2 and U5's quiescent draw, a few mA at most).
3. Fit the SuperMini. WAGO alone: +3V3 at U5 about 3.3 V, and the module's 5V pin (VBUS) well
   below the WAGO voltage (only the module's BAT60J leakage reaches it). USB alone: +5V about
   VBUS less D2, and the board runs. WAGO and USB from a computer together: no current into the
   USB port (an inline USB power meter should read the host supplying, never receiving), and
   none back into the WAGO supply. Measure +3V3 and U5's temperature with the Wi-Fi AP up and
   CAN transmitting.
4. Serial 2 with the Maestro (VIO2 on 5 V): scope J6 pin 4 for a high of at least 4 V and clean
   edges at 115200 baud; servo commands work. Serial 1 with the WCB (VIO1 on 3.3 V): commands
   in and out.
5. Reset or reflash the C3 with the Maestro running: no serial garbage moves the servos.
6. CAN: talk to another PunderWorks node, with and without SH1 fitted.

## Layout

`scripts/pcb/place_v1.py` made the starting layout (2026-12-07): 57 x 45 mm, two layers, a GND
pour on each side, M3 holes in the corners (board-only footprints). The top edge was later moved
up 2 mm (57 x 47 mm) to give the serial ports' pin labels room above the connectors; the top
holes moved with it, 3.5 mm in from both edges like the others.

- Top edge: J5 (Serial 1) and J6 (Serial 2), each with its VIO jumper underneath (3V3 left, 5V
  right) and its GND/3V3 PTCs beside it; the RX/TX buffers (U3, U4) and their pulls below.
- Right side: the SuperMini (U1) on its sockets, USB toward the board centre and the ceramic
  antenna 1 mm inside the right edge, over a copper keep-out. USB access isn't needed: firmware
  updates go over Wi-Fi (and CAN later), and the module unplugs. U5 (3.3 V regulator) and its
  caps C5/C6 sit under the module between its two rows of pin labels; D2 (VBUS into +5V) sits
  just left of the top socket, beside the module's 5V pin.
- Bottom edge: J1 (WAGO, wires in from the bottom edge) with D1 and C1, J2/J3 (CAN) with U2,
  F1, R1 and the TERM jumper (J4). The PunderWorks logo is on the front, bottom right.

Low parts may sit under the SuperMini (it stands about 11 mm up on its sockets); its courtyard
covers only the socket strips. Parts will be moved by hand from here: once routing starts, don't
rerun the script.

Routed by hand. The two GND pours are stitched by `scripts/pcb/stitch_gnd.py` (2026-12-07):
69 tented 0.6/0.3 mm vias, on a 4 mm grid wherever a via fits wholly inside both pours and outside
courtyards, the antenna keep-out and the logo, plus at least two in every separate top-side GND
piece and one beside each decoupling cap's ground pad (C2-C6). U5's tab gets no via of its own:
the nearest spot is inside the pad, and an unfilled via there wicks solder from the joint. The
tab connects solidly to the top pour instead. The routing had cut off a
top-side GND piece between J8 and the SuperMini's top socket row (about 31-40 mm across, 11-15.5 mm
down from the top-left corner); its two vias tie it to the bottom pour. Rerun the script after
rerouting: it only fills gaps, and it refills the zones before and after.

Silkscreen: like the CAN ports, each serial port's pin labels sit on the connector's short side
(above it, in the top strip) and its SERIAL label below it, centred on the port. The serial pin
labels and the VIO jumpers' 3V3/5V labels are 1.0 mm high but 0.8 mm wide, so they don't run
together at 2.5 mm pitch. Hand-placed parts (connectors, jumpers, the
SuperMini) carry no reference on the silkscreen: they're not placed by the assembler, and the
function labels (SERIAL, CAN, TERM, pin names) identify them. Labels go outside the parts' bodies
so they can still be read once the parts are fitted: the WAGO input's `+5V` and `GND` sit above
its courtyard, over their pins. DRC
is clean: no violations, no unconnected items.

## Fab files

Status (2026-12-07): 57 x 47 mm, 2 layers, 1.6 mm, 1 oz, ENIG, blue mask, white silk; minimum
track 0.25 mm, clearance 0.2 mm, via 0.6/0.3 mm, all within PCBWay's standard process. DRC (all
severities, zones refilled) 0 violations / 0 unconnected; `stackup check` 38 parts / 25 nets,
0/0/0; PCB sync clean; BOM check clean. Not yet ordered.

The fab files are in [`production/`](production/):
- **`production/gerbers/`:** Gerbers and the job file, plus the PTH/NPTH drills with their maps.
- **`production/bom/`:**
  - `BodyController-bom.csv` is the full purchasing BOM from `stackup bom`.
  - `BodyController-bom-smt.csv` is the assembly BOM. It leaves out every `Hand`/`DNP` part.
  - `BodyController-pos.csv` is the placement file.

The placement file and the SMT BOM list the same 24 SMD parts, all on the top. The hand-soldered parts are the full BOM's DNP lines:
- the connectors, the VIO and TERM headers, the SuperMini sockets and the module;
- the shunts, which are loose.

The board plots with drill marks off (`drillshape 0`): a fab's copper Gerbers carry no drill marks.
Its title block sets revision 1.0, which the Gerbers carry.

Regenerate after any board change. **Refill and save the pours first**, because the exporters plot
the fills stored in the board file:

```sh
K=/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli; B=PCB/BodyController.kicad_pcb; O=PCB/production
$K pcb drc --refill-zones --save-board --severity-all -o /tmp/drc.rpt $B   # refill, save, and check
rm -f $O/gerbers/*
$K pcb export gerbers --board-plot-params -o $O/gerbers/ $B
$K pcb export drill --excellon-separate-th --generate-map --map-format gerberx2 -o $O/gerbers/ $B
$K pcb export pos --format csv --units mm --side both -o $O/bom/BodyController-pos.csv $B
stackup bom PCB/stackup/board.kdl --locked -o $O/bom/BodyController-bom.csv
python3 -c 'import csv; r=list(csv.DictReader(open("PCB/production/bom/BodyController-bom.csv"))); f=[k for k in r[0] if k not in ("Hand","DNP")]; o=open("PCB/production/bom/BodyController-bom-smt.csv","w",newline=""); o.write(",".join(f)+"\n"); w=csv.DictWriter(o,f,quoting=csv.QUOTE_ALL,lineterminator="\n"); [w.writerow({k:x[k] for k in f}) for x in r if x["Hand"]!="Yes" and x["DNP"]!="Yes" and x["Value"]!="MountingHole"]'
```

Order from a tagged commit (`bodycontroller-rev1.0`) so the order traces back to its source.

Stock on 2026-12-07 (Mouser / DigiKey / LCSC):
- **U3, SN74LVC2G34DCKR, is thin:** 0 at Mouser, not listed at DigiKey, about 2,400 at LCSC. Its second source, Nexperia 74LVC2G34GW,125, has 5,460 at Mouser.
- **U5, AP7361C-33Y5-13:** 4,847 at Mouser, 14,580 at DigiKey, none at LCSC (C460397, Extended at JLCPCB). Its BOM value reads `AP7361C-33Y5`, set on the placement: the Stackup library's symbol name, `AP7361C-33E`, is the SOT223 part (AP7361C p. 13).
- **Out at one distributor but stocked at the others:** SN65HVD230DR (0 at Mouser), WAGO 2601-1102 (0 at Mouser; due 2026-12-11) and B3B-XH-A (0 at Mouser).

Recheck every line on the day of the order.

## Accepted risks and known gaps

- **The module's ME6211 is driven from its output when the carrier powers the board alone.**
  The carrier feeds the SuperMini's 3V3 pin and never its 5V pin (USB VBUS), so USB can be
  plugged into a computer with the WAGO powered (fixed 2026-12-07; the first layout drove VBUS
  and pushed 0.3-0.4 A into the host, `scripts/spice/usb_power_sim.py --old`). With no USB, the
  ME6211's input rests on its own body diode about 0.45 V below its output, past its VOUT ≤ VIN
  + 0.3 V absolute maximum (ME6211 p. 5). The current is only its own ≈ 40 µA quiescent draw and
  the BAT60J's leakage, the same condition as any SuperMini powered through its 3V3 pin.
  Accepted.
- **U5's tab land is narrower than Diodes' suggested pad layout.** U5 uses KiCad's
  `SOT-89-5` footprint from the Stackup library: its leads, pitch and body match the SOT89-5
  outline (AP7361C p. 17), but its tab strip is 1.0 mm wide where Diodes' land pattern is 1.93 mm
  (p. 20), so part of the package's 1.73 mm tab is unsoldered. That costs heat spreading, not the
  joint, and U5 averages about 0.34 W (see the DC table). Accepted for rev 1.0; worth a
  Diodes-pattern footprint in the Stackup library.
- **No ESD/TVS parts on the connectors,** as on the other PunderWorks CAN boards: the cables stay
  inside the droid. The serial lines reach the C3 only through the LVC buffers, and the SN65HVD230's bus
  pins are rated beyond ±16 kV HBM (TI datasheet, p. 1).
