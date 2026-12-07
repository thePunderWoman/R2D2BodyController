#!/usr/bin/env python3
"""USB back-feed and supply-ordering checks for the carrier's power entry.

The SuperMini's 5V pin is its USB VBUS. On v1.0 the WAGO supply (through D1) drove that pin, so
with USB plugged into a computer the carrier could push current into the host's VBUS. The fix: the
carrier never drives the 5V pin. A carrier regulator (U5, AP7361C-33) feeds the module's 3V3 pin
from +5V, and +5V is a diode-OR of the WAGO (through D1) and the module's VBUS (through D2):

    WAGO --D1-->+--- +5V ---> U5 AP7361C ---> +3V3 ---> module 3V3 pin, CAN, buffers, ports
    VBUS --D2-->+                               ^
    VBUS --BAT60J--> ME6211 (on the module) ----+

Checks, each across supply and load corners:
- the USB host never takes current from the carrier (the bug being fixed);
- U5 never has OUT above IN + 0.3 V (AP7361C absolute maximum, datasheet p. 4);
- +3V3 stays in regulation, and +5V stays above 4 V for the Maestro's TX high (VIO = 5 V);
- the module's ME6211 OUT - IN when the carrier powers the board alone (its absolute maximum is
  VIN + 0.3 V, ME6211 datasheet p. 5). Its input then has no source but its own pass device's body
  diode, so this is reported, with the current involved, rather than passed.

    python3 scripts/spice/usb_power_sim.py               # every scenario, the fixed circuit
    python3 scripts/spice/usb_power_sim.py --old         # v1.0: D1 straight to the module's 5V pin
    python3 scripts/spice/usb_power_sim.py --scenario both

Models are generic: Schottky fits for SS14 (VF about 0.41 V at 1 A against Vishay's 0.50 V max)
and BAT60J, and behavioural LDOs (a regulated, source-only pass element with a silicon body diode
from OUT to IN and a resistor for quiescent current). The module's capacitors are assumptions.
"""
import argparse
import sys

from ngspice_harness import NgSpice, report
from spice_lib import corners, peak, run_matrix, switch_model

# ---- Component values (keep in sync with board.kdl) ---------------------------------------------
C_5V = "10u"        # C1, bulk on +5V
C_U5_IN = "10u"     # C5, U5 input capacitor
C_U5_OUT = "10u"    # C6, U5 output capacitor
C_MOD_VBUS = "10u"  # module VBUS capacitance (assumed)
C_MOD_LDO_IN = "1u"  # ME6211 input capacitor on the module (assumed)
C_MOD_3V3 = "10u"   # module 3V3 capacitance (assumed)

# ---- Limits and their sources ----------------------------------------------------------------------
OUT_OVER_IN = 0.3    # V; AP7361C and ME6211 absolute maximum: OUT <= VIN + 0.3 V
V3V3_MIN = 3.2       # V; SN65HVD230 needs 3.0 V; 3.2 V leaves margin for the ±1 % regulator
V5_VIO_MIN = 4.0     # V; Maestro RX needs > 4 V for a reliable high (Pololu user's guide 5.b)
BACKFEED_MAX = 1e-4  # A; current into the USB host. Leakage only; v1.0 pushes amps
R_CABLE = 0.25       # ohm, USB cable and connector

SS14 = "D(IS=5e-6 N=1.1 RS=0.06 CJO=100p BV=40)"
BAT60J = "D(IS=2e-6 N=1.0 RS=0.2 CJO=30p BV=10)"
BODY = "D(IS=1e-12 N=1.0 RS=0.5)"   # silicon body diode of an LDO's PMOS pass device

LDO = """.subckt LDO in out vset=3.3 vdo=0.15 rq=80k
Rq in 0 {rq}
Breg reg 0 V = min({vset}, max(V(in) - {vdo}, 0))
Bpass in out I = max(0, min(1.5, 20 * (V(reg) - V(out))))
Dbody out in DBODY
.ends"""


def netlist(old, wago, host, load, wago_at, host_at, tstop="20m"):
    """`wago`/`host` are source voltages (None = absent); `*_at` when each is connected (s)."""
    def source(name, node, volts, at):
        if volts is None:
            return f"R{name} {node} 0 1G"
        return (f"V{name} {name}_src 0 {volts}\n"
                f"S{name} {name}_src {node} {name}_ctl 0 SWM\n"
                f"V{name}_ctl {name}_ctl 0 PWL(0 0 {at} 0 {at + 50e-6} 1 10 1)")

    if old:
        power = f"""* v1.0: D1 into +5V, which is the module's 5V pin (VBUS)
D1 wago p5v SS14
Rtie p5v vbus 1m
* no carrier regulator: the module's ME6211 makes +3V3"""
    else:
        power = f"""D1 wago p5v SS14
D2 vbus p5v SS14
XU5 p5v v3 LDO vset=3.3 vdo=0.15 rq=80k
Cu5i p5v 0 {C_U5_IN}
Cu5o v3 0 {C_U5_OUT}"""
    return f"""* carrier power entry, USB back-feed check
.model SS14 {SS14}
.model BAT60J {BAT60J}
.model DBODY {BODY}
{switch_model('SWM', ron=0.05)}
{LDO}
{source('wago', 'wago', wago, wago_at)}
{source('host', 'hostc', host, host_at)}
Rcable hostc vbus {R_CABLE}
{power}
C5v p5v 0 {C_5V}
* module: VBUS -> BAT60J -> ME6211 -> 3V3
Cvbus vbus 0 {C_MOD_VBUS}
Dbat vbus me_in BAT60J
Cmein me_in 0 {C_MOD_LDO_IN}
XME me_in v3 LDO vset=3.29 vdo=0.2 rq=80k
Cm3 v3 0 {C_MOD_3V3}
Rload v3 0 {3.3 / load:.3f}
.tran 2u {tstop} uic
.end
"""


NODES = ["p5v", "v3", "vbus", "hostc", "me_in", "wago"]


def backfeed(tr, after):
    """Largest current into the host (A) once it is connected."""
    i = [(v - h) / R_CABLE for t, v, h in zip(tr.time, tr["vbus"], tr["hostc"]) if t > after + 1e-4]
    return max(i) if i else 0.0


def end(tr, node):
    return tr[node][-1]


def u5_over(tr, after=0.0):
    """Largest U5 OUT - IN (V), from `after`."""
    return max(o - i for t, o, i in zip(tr.time, tr["v3"], tr["p5v"]) if t >= after)


def me_over(tr):
    return end(tr, "v3") - end(tr, "me_in")


LOADS = (0.03, 0.35)   # +3V3: idle, and the C3's radio peak plus the carrier


def scenarios(old):
    def common(tr, host_at=None, u5=True):
        notes, ok = [], True
        v3, v5 = end(tr, "v3"), end(tr, "p5v")
        ok &= v3 >= V3V3_MIN
        notes.append(f"+3V3 {v3:.2f} V, +5V {v5:.2f} V")
        if not old:
            ok &= v5 >= V5_VIO_MIN
            if u5:
                # The first 200 µs is the input ramping through U5's dropout before any load.
                over = u5_over(tr, after=2e-4)
                ok &= over <= OUT_OVER_IN
                notes.append(f"U5 OUT-IN max {over:+.2f} V")
        if host_at is not None:
            i = backfeed(tr, host_at)
            ok &= i <= BACKFEED_MAX
            notes.append(f"into host {i * 1e3:.3f} mA")
        return ok, ", ".join(notes)

    def wago_only(sim):
        def build(wago, load):
            return netlist(old, wago, None, load, 1e-3, 0)

        def check(tr, c):
            ok, detail = common(tr)
            if not old:
                detail += f", ME6211 OUT-IN {me_over(tr):+.2f} V (ME_IN {end(tr, 'me_in'):.2f} V)"
            return ok, detail
        return run_matrix(sim, "wago-only", build, corners(wago=(4.75, 5.25), load=LOADS),
                          NODES, check)

    def usb_only(sim):
        def build(host, load):
            return netlist(old, None, host, load, 0, 1e-3)

        def check(tr, c):
            return common(tr, host_at=1e-3)
        return run_matrix(sim, "usb-only", build, corners(host=(4.75, 5.25), load=LOADS),
                          NODES, check)

    def usb_into_powered(sim):
        """WAGO already on, USB cable plugged in at 8 ms."""
        def build(wago, host, load):
            return netlist(old, wago, host, load, 1e-3, 8e-3)

        def check(tr, c):
            return common(tr, host_at=8e-3)
        return run_matrix(sim, "usb-plug", build,
                          corners(wago=(4.75, 5.25), host=(4.75, 5.25), load=LOADS), NODES, check)

    def wago_into_usb(sim):
        """USB already on, WAGO connected at 8 ms."""
        def build(wago, host, load):
            return netlist(old, wago, host, load, 8e-3, 1e-3)

        def check(tr, c):
            return common(tr, host_at=1e-3)
        return run_matrix(sim, "wago-plug", build,
                          corners(wago=(4.75, 5.25), host=(4.75, 5.25), load=LOADS), NODES, check)

    return {"wago": wago_only, "usb": usb_only, "usb-plug": usb_into_powered,
            "wago-plug": wago_into_usb}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--old", action="store_true", help="simulate v1.0 instead of the fix")
    parser.add_argument("--scenario", default="all")
    args = parser.parse_args(argv)
    table = scenarios(args.old)
    names = list(table) if args.scenario == "all" else [args.scenario]
    sim = NgSpice()
    rows = [row for n in names for row in table[n](sim)]
    return report(rows)


if __name__ == "__main__":
    sys.exit(main())
