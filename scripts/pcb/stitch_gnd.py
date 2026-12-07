"""Add GND stitching vias between the two GND pours. Adapted from DroidPowerSense's 4-layer script.

Run with KiCad's bundled Python, with the board closed in KiCad. It refills the zones before
placing anything (it reads the fills to find where a via fits) and after, and saves the board:

    /Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3 \
        scripts/pcb/stitch_gnd.py PCB/BodyController.kicad_pcb

Then rerun DRC.

A via is placed only where it sits wholly inside the GND fill on both F.Cu and B.Cu. Those fills
already keep their zone clearance from every other net, so a via inside them clears the other
copper on both layers. It also has to clear every drill by the hole-to-hole rule, and stay out of
rule areas that forbid vias (the SuperMini antenna keep-out), out of footprint courtyards (which
also keeps vias from under the M3 screw heads) and off the logo.

The board is stitched on a GRID mm grid. Every F.Cu GND piece that ends up with fewer than
MIN_PER_ISLAND vias then gets more, chosen on a fine search grid as far as possible from the vias
it already has: this is what ties an isolated top-side piece to the bottom pour. Running the
script again only fills gaps: a grid point within GRID/2 of an existing GND via is skipped.

Finally each decoupling cap's ground pad in PAD_VIAS gets its own via, unless one is already
within PAD_VIA_DIST of the pad's edge: the via goes at the nearest spot that fits (courtyards
allowed, since the pad is inside one) and is joined to the pad by a short track.

Vias are 0.6/0.3 mm (the Default net class) and tented by the board's setup.
"""

import math
import sys

import pcbnew

GRID = 4.0          # mm, general stitching pitch
FINE = 0.1          # mm, search step inside a piece that needs more vias
MIN_PER_ISLAND = 2
VIA_D = 0.6
VIA_DRILL = 0.3
HOLE_TO_HOLE = 0.25
LOGO_MARGIN = 0.5   # mm kept clear around the logo
# Decoupling caps' ground pads: CAN transceiver, RX buffer, TX buffer, U5 in and out.
PAD_VIAS = ["C2.2", "C3.2", "C4.2", "C5.2", "C6.2"]
PAD_VIA_DIST = 1.0
PAD_SEARCH = 2.5
PAD_TRACK_W = 0.3

MM = pcbnew.FromMM
LAYERS = (pcbnew.F_Cu, pcbnew.B_Cu)


def gnd_fills(board, gnd):
    fills = {}
    for z in board.Zones():
        if z.GetNetCode() != gnd or z.GetIsRuleArea():
            continue
        for layer in z.GetLayerSet().Seq():
            poly = fills.setdefault(layer, pcbnew.SHAPE_POLY_SET())
            poly.Append(z.GetFilledPolysList(layer))
    return fills


class Placer:
    def __init__(self, board):
        self.board = board
        self.gnd = board.GetNetcodeFromNetname("GND")
        r = MM(VIA_D / 2)
        fills = gnd_fills(board, self.gnd)
        self.inner = {}
        for layer in LAYERS:
            poly = pcbnew.SHAPE_POLY_SET(fills[layer])
            poly.Deflate(r + MM(0.01), pcbnew.CORNER_STRATEGY_ROUND_ALL_CORNERS, MM(0.005))
            self.inner[layer] = poly
        self.f_islands = fills[pcbnew.F_Cu]

        self.drills = []
        for t in board.GetTracks():
            if isinstance(t, pcbnew.PCB_VIA):
                p = t.GetPosition()
                self.drills.append((p.x, p.y, t.GetDrillValue() / 2))
        self.courtyards = []
        self.no_go = []
        for fp in board.GetFootprints():
            for cy in (fp.GetCourtyard(pcbnew.F_CrtYd), fp.GetCourtyard(pcbnew.B_CrtYd)):
                if cy.OutlineCount():
                    self.courtyards.append(cy)
            for pad in fp.Pads():
                if pad.HasHole():
                    p = pad.GetPosition()
                    d = pad.GetDrillSize()
                    self.drills.append((p.x, p.y, max(d.x, d.y) / 2))
            if fp.GetReference().startswith("LOGO"):
                bb = fp.GetBoundingBox(False)
                bb.Inflate(MM(LOGO_MARGIN))
                self.no_go.append(bb)
        self.keepouts = []
        zones = list(board.Zones())
        for fp in board.GetFootprints():
            zones.extend(fp.Zones())
        for z in zones:
            if z.GetIsRuleArea() and z.GetDoNotAllowVias():
                self.keepouts.append(z.Outline())
        self.added = []

    def fits(self, pt, allow_courtyard=False):
        r = MM(VIA_D / 2)
        if any(bb.Contains(pt) for bb in self.no_go):
            return False
        if not all(self.inner[layer].Contains(pt) for layer in LAYERS):
            return False
        if any(ko.Collide(pt, r) for ko in self.keepouts):
            return False
        if not allow_courtyard and any(cy.Contains(pt) for cy in self.courtyards):
            return False
        hr = MM(VIA_DRILL / 2)
        return all(math.hypot(pt.x - x, pt.y - y) >= hr + dr + MM(HOLE_TO_HOLE)
                   for x, y, dr in self.drills)

    def add(self, pt):
        via = pcbnew.PCB_VIA(self.board)
        via.SetPosition(pt)
        via.SetWidth(MM(VIA_D))
        via.SetDrill(MM(VIA_DRILL))
        via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
        via.SetNetCode(self.gnd)
        self.board.Add(via)
        self.drills.append((pt.x, pt.y, MM(VIA_DRILL) / 2))
        self.added.append(pt)

    def gnd_vias(self):
        return [t.GetPosition() for t in self.board.GetTracks()
                if isinstance(t, pcbnew.PCB_VIA) and t.GetNetCode() == self.gnd]

    def gnd_via_within(self, pt, dist):
        return any(math.hypot(pt.x - v.x, pt.y - v.y) < dist for v in self.gnd_vias())

    def grid_pass(self):
        bb = self.board.GetBoardEdgesBoundingBox()
        step = MM(GRID)
        x0 = bb.GetX() + (bb.GetWidth() % step) // 2
        y0 = bb.GetY() + (bb.GetHeight() % step) // 2
        y = y0
        while y <= bb.GetBottom():
            x = x0
            while x <= bb.GetRight():
                pt = pcbnew.VECTOR2I(int(x), int(y))
                if not self.gnd_via_within(pt, MM(GRID / 2)) and self.fits(pt):
                    self.add(pt)
                x += step
            y += step

    def island_pass(self):
        report = []
        for i in range(self.f_islands.OutlineCount()):
            outline = self.f_islands.Outline(i)
            have = [p for p in self.gnd_vias() if outline.PointInside(p)]
            before = len(have)
            bb = outline.BBox()
            cands = []
            y = bb.GetY()
            while y <= bb.GetBottom():
                x = bb.GetX()
                while x <= bb.GetRight():
                    pt = pcbnew.VECTOR2I(int(x), int(y))
                    if outline.PointInside(pt):
                        cands.append(pt)
                    x += MM(FINE)
                y += MM(FINE)
            for allow_cy in (False, True):
                while len(have) < MIN_PER_ISLAND:
                    best, best_d = None, -1
                    for pt in cands:
                        d = min((math.hypot(pt.x - h.x, pt.y - h.y) for h in have), default=0)
                        if d > best_d and self.fits(pt, allow_cy):
                            best, best_d = pt, d
                        if not have and best is not None:
                            break
                    if best is None:
                        break
                    self.add(best)
                    have.append(best)
            report.append((bb, before, len(have)))
        return report

    def pad_pass(self):
        report = []
        for name in PAD_VIAS:
            ref, num = name.split(".")
            fp = self.board.FindFootprintByReference(ref)
            pad = next(p for p in fp.Pads() if p.GetNumber() == num)
            if pad.GetNetCode() != self.gnd:
                report.append((name, "not on GND, skipped"))
                continue
            near = pad.GetBoundingBox()
            near.Inflate(MM(PAD_VIA_DIST))
            if any(near.Contains(v) for v in self.gnd_vias()):
                report.append((name, "already has a via"))
                continue
            c = pad.GetPosition()
            area = pad.GetBoundingBox()
            area.Inflate(MM(PAD_SEARCH))
            best, best_d = None, None
            y = area.GetY()
            while y <= area.GetBottom():
                x = area.GetX()
                while x <= area.GetRight():
                    pt = pcbnew.VECTOR2I(int(x), int(y))
                    d = math.hypot(pt.x - c.x, pt.y - c.y)
                    if (best_d is None or d < best_d) and self.fits(pt, allow_courtyard=True):
                        best, best_d = pt, d
                    x += MM(FINE)
                y += MM(FINE)
            if best is None:
                report.append((name, "NO ROOM for a via"))
                continue
            self.add(best)
            track = pcbnew.PCB_TRACK(self.board)
            track.SetStart(c)
            track.SetEnd(best)
            track.SetWidth(MM(PAD_TRACK_W))
            track.SetLayer(pcbnew.F_Cu)
            track.SetNetCode(self.gnd)
            self.board.Add(track)
            report.append((name, f"via {best_d / 1e6:.2f} mm from the pad centre"))
        return report


def main(path):
    board = pcbnew.LoadBoard(path)
    edges = board.GetBoardEdgesBoundingBox()
    ox, oy = int(edges.GetX()), int(edges.GetY())   # copy: GetOrigin() of a temporary dangles
    rel = lambda v: (pcbnew.ToMM(v.x - ox), pcbnew.ToMM(v.y - oy))  # noqa: E731
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    placer = Placer(board)
    placer.grid_pass()
    grid_count = len(placer.added)
    island_report = placer.island_pass()
    island_count = len(placer.added) - grid_count
    pad_report = placer.pad_pass()
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(path, board)
    print(f"added {len(placer.added)} GND vias ({grid_count} on the grid, {island_count} for "
          f"F.Cu pieces, {len(placer.added) - grid_count - island_count} at decoupling pads)")
    for name, what in pad_report:
        print(f"  {name}: {what}")
    for bb, before, after in island_report:
        x0, y0 = rel(pcbnew.VECTOR2I(bb.GetX(), bb.GetY()))
        x1, y1 = rel(pcbnew.VECTOR2I(bb.GetRight(), bb.GetBottom()))
        flag = "" if after >= MIN_PER_ISLAND else "  <-- NO ROOM for a via"
        print(f"  F.Cu GND piece ({x0:.1f}, {y0:.1f})-({x1:.1f}, {y1:.1f}): "
              f"{before} -> {after} vias{flag}")


if __name__ == "__main__":
    main(sys.argv[1])
