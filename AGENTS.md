# Body Controller

Firmware and carrier board for the R2-D2 body controller. An ESP32-C3 SuperMini runs the door and
utility-arm sequences and routes serial traffic between the WCB, a Pololu Mini Maestro 12 (servos)
and the RGB-DPL panel controller. The carrier board puts the SuperMini on the PunderWorks CAN bus
and gives it locking connectors for power and both serial ports. See [README.md](README.md) for
the firmware and its command set.

## Design principles

Hardware requirements and the decisions behind them go in [PCB/README.md](PCB/README.md). Read it
before changing the hardware, and add to it rather than re-deciding something already settled there.

- Keep the board small, simple and inexpensive. Don't add parts the job doesn't need.
- Prefer common parts (several makers, broadly stocked, one package per name).

## Repository layout

- `src/`, `include/` — firmware (PlatformIO, Arduino on the ESP32-C3). `include/config.h` holds
  the pin assignments; keep them in step with the GPIO table in `PCB/README.md`.
- `test/` — native firmware unit tests (`test_logic/`, `test_capi/`; see Firmware below).
- `PCB/` — hardware. `PCB/stackup/` holds the Stackup design (`board.kdl`, `parts.kdl`),
  `PCB/datasheets/` the manufacturer datasheets (fetched with the `pcb-design` skill's
  `datasheet.py`, with source URL and hash in `manifest.json`), `PCB/libraries/` the board's own
  footprints and 3D models, and the KiCad project (`BodyController.*`) lives beside them.
- `scripts/build_info.py` — pre-build script: the firmware id and build date CAPI reports.
- `scripts/pcb/` — KiCad Python helpers (`place_v1.py` made the starting layout; don't rerun
  it once routing has started. `stitch_gnd.py` adds GND stitching vias; rerun it after rerouting).
- `ci/` — the Cargo-locked Stackup CLI (`ci/stackup/`), the PCB sync check and the KiCad
  installer the workflow uses.
- `manifest.kdl` — pins the Stackup parts library (`stackup-eda/library`) by commit.

## Hardware design (Stackup)

The electrical design is Stackup KDL, not KiCad schematics (there are none). Hardware work
(circuit, parts, KDL, KiCad layout, BOM, fab orders) follows the `pcb-design` skill.

- Check the design with `stackup check PCB/stackup/board.kdl --locked`.
- After any change to the KDL, sync `PCB/BodyController.kicad_pcb` from it with the Stackup KiCad
  plugin (never edit footprint nets by hand) and commit the PCB with the KDL. Footprints record
  their `board.kdl` line, so even reordering lines needs a resync.
- A part that isn't specific to this board belongs in the Stackup library, not in the board's
  `parts.kdl`.
- Mounting holes and logos are KiCad `board_only` footprints, not in the KDL; the sync leaves
  them alone.
- The board is fabricated and its SMD parts assembled at PCBWay. Source parts from Mouser and
  DigiKey first; record LCSC numbers where they exist. Connectors, the SuperMini sockets and the
  termination jumper are through-hole and hand-soldered: give each `hand=#true` in `board.kdl`
  so the sync keeps them out of the position files and the assembly BOM. Don't set those
  attributes by hand.
- CI (`.github/workflows/ci.yml`) runs the Cargo-locked Stackup check (`ci/stackup/`, CLI
  0.3.0), the purchasing BOM export, the PCB sync check (`ci/check_pcb_sync.py`, against the
  Stackup v0.3.0 KiCad plugin) and KiCad DRC (errors and unconnected items) on changes to `PCB/`, `ci/` or `manifest.kdl`. The only required check on `main`
  should be `CI Result`; add any new job to its `needs` list.
- Production files live in `PCB/production/` (`gerbers/`, `bom/`). Regenerate them with the
  commands under "Fab files" in `PCB/README.md` after any board change, and commit them with it.
- Export the purchasing BOM with
  `stackup bom PCB/stackup/board.kdl --locked -o bodycontroller-bom.csv`. Keep `value=`
  human-readable; put exact purchasing choices in `manufacturer=`, `mpn=` and distributor fields.

## Firmware

**Test coverage**
- All new logic gets unit tests in `test/`, running on a native PlatformIO environment
  (`pio test -e native`) with no hardware. Do not add test dependencies that need Arduino or
  physical hardware.
- Keep hardware-touching code (UART, TWAI, Wi-Fi and NVS wrappers) thin; put command parsing,
  sequencing and CAN frame handling in plain, hardware-agnostic code that is compiled and
  covered natively.
- Every bug fix gets a regression test that would have caught it.
- Coverage thresholds catch regressions; they are not targets. Don't lower one to get a PR
  through.

**Build verification**
- Verify the real firmware build locally (`pio run`) before pushing. Fix a broken build before
  opening or merging a PR. The build needs `include/wcb_secrets.h` (gitignored; copy
  `include/wcb_secrets.h.example`).

## Git workflow

**All changes go through pull requests — never push directly to `main`.** History is linear:
rebase, never merge. Land PRs with `gh pr merge --rebase`. The remote is `thePunderWoman`
(`thePunderWoman/R2D2BodyController`).

1. Create a feature branch, make the changes, then open a PR:
   ```
   git push thePunderWoman <branch>
   gh pr create ...
   ```
2. Because PRs land by rebase, `git branch -d` and `--merged` won't recognize a landed branch.
   Confirm via `git log --oneline` or `gh pr view <branch> --json state`, then
   `git branch -D <branch>`.
