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
| Power | 5 V in on a through-hole WAGO 2601-1102 terminal, with reverse-polarity protection. No 5 V out on any connector. |
| CAN | PunderWorks CAN standard (reference designs WirelessCAN, DroidCANBridge, DroidPowerSense v1): the C3's TWAI controller, classic CAN 2.0; two 3-pin JST-XH connectors (daisy-chain in/out), pinout `1 CAN_GND, 2 CANL, 3 CANH`, printed on the silkscreen; CAN_GND to board GND through a PTC; jumper-selectable 120 Ω termination; no power on the CAN connector. |
| Serial: WCB | UART0 (shared trunk: WCB commands in, HCR and RGB-DPL commands out). 3-pin JST-XH: GND, RX (into this board), TX (out). 3.3 V logic both ways. |
| Serial: Maestro | UART1 to a Pololu Mini Maestro 12 (Compact Protocol), plus its RST and ERR lines. 5-pin JST-XH: GND, RX, TX, RST, ERR. The Maestro's TX and ERR are 5 V outputs, so they are level-translated before reaching the C3 (see Decisions). |
| Assembly | Fabricated and SMD-assembled at PCBWay, top side only. Connectors, SuperMini sockets and the termination jumper are through-hole and hand-soldered. Parts sourced from Mouser and DigiKey first. |

## GPIO plan (proposed, not yet verified)

From the current firmware (`include/config.h`). Still to confirm against the SuperMini's pinout
and the ESP32-C3 datasheet's strap and reset-state tables before it goes into `board.kdl`.

| GPIO | Use | Firmware name |
|---|---|---|
| 20 | UART0 RX ← WCB | `WCB_RX_PIN` |
| 21 | UART0 TX → WCB | `WCB_TX_PIN` |
| 3 | UART1 RX ← Maestro TX (5 V, translated) | `MAESTRO_RX_PIN` |
| 4 | UART1 TX → Maestro RX | `MAESTRO_TX_PIN` |
| 5 | Maestro RST (active low; Maestro pulls it up internally) | `MAESTRO_RST_PIN` |
| 6 | Maestro ERR (5 V, translated) | `MAESTRO_ERR_PIN` |
| 7, 10 (candidates) | CAN TX / RX | new |
| 8 | SuperMini on-board LED (strap) | `STATUS_LED` |
| 2, 9 | straps, left unused | |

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
