"""Initial placement, outline, mounting holes and ground pours for BodyController.kicad_pcb.

Run with KiCad's bundled Python, with the board closed in KiCad:

    /Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3 \
        scripts/pcb/place_v1.py PCB/BodyController.kicad_pcb

It sets every footprint's position and rotation, replaces the board outline, the GND pours, the
mounting holes, the logo and the silkscreen labels it owns, and refills the zones. It does not
route. Coordinates are millimetres from the board's top-left corner. This is the one-time
starting layout; once routing starts, move parts in KiCad rather than rerunning this.

Parts are placed by their courtyard: BOX entries give the top-left corner of the courtyard's
bounding box after rotation, so the numbers below are edge-to-edge distances.
"""

import sys
from pathlib import Path

import pcbnew

ORIGIN = (100.0, 100.0)
W, H = 57.0, 45.0
HOLE_INSET = 3.5

# ref: (x, y, rotation) of the courtyard bounding box's top-left corner.
BOX = {
    # Top edge: the two serial ports, pin row parallel to the edge, wires up.
    "J5": (7.0, 1.0, 0),      # Serial 1 (UART0), JST-XH 4
    "J6": (21.0, 1.0, 0),     # Serial 2 (UART1), JST-XH 4
    # VIO jumpers, horizontal, under each port: 3V3 on the left, 5V on the right.
    "J7": (9.9, 9.0, 90),
    "J8": (23.9, 9.0, 90),
    # Serial 1 GND/3V3 PTCs in the left column; Serial 2's right of J8.
    "F2": (2.0, 9.0, 90),     # S1 GND
    "F4": (2.0, 14.0, 90),    # S1 3V3
    "F3": (39.0, 8.6, 0),     # S2 GND
    "F5": (44.0, 8.6, 0),     # S2 3V3
    # RX buffer (U3) and TX buffer (U4), below the jumpers.
    "U3": (9.0, 14.5, 0),
    "U4": (17.0, 14.5, 0),
    # SuperMini on the right, USB toward the board centre. Its courtyard covers only the socket
    # strips; the module body runs 1.34 mm further at the antenna end, kept 1 mm inside the edge.
    "U1": (W - 20.8 - 1.34 - 1.0, 12.0, 90),
    # Power entry, bottom-left: WAGO wire entry on the bottom edge.
    "J1": (7.5, H - 15.5 - 0.8, 0),
    "D1": (18.5, 21.0, 90),
    # CAN, bottom edge.
    "J2": (19.0, H - 6.75 - 1.0, 0),
    "J3": (30.5, H - 6.75 - 1.0, 0),
    "U2": (22.5, 26.5, 0),    # SN65HVD230
    "F1": (19.5, 32.0, 0),    # CAN_GND PTC, above J2 pin 1
    "R1": (31.5, 31.0, 90),   # 120 Ω terminator
    "J4": (34.0, 31.0, 90),   # TERM jumper, horizontal
}

# Small parts placed by centre: ref: (x, y, rotation).
CENTRE = {
    "C1": (25.4, 21.9, 90),   # 10 µF on +5V, beside D1's cathode
    "C2": (25.6, 25.0, 0),    # 100 nF at U2 VCC
    "C3": (13.2, 15.6, 90),   # 100 nF at U3 VCC
    "C4": (21.2, 15.6, 90),   # 100 nF at U4 VCC
    "R2": (9.6, 19.2, 90),    # S1 RX idle-high (100 kΩ)
    "R3": (11.4, 19.2, 90),   # S2 RX idle-high (100 kΩ)
    "R4": (17.6, 19.2, 90),   # GPIO21 pull-up (10 kΩ)
    "R5": (19.4, 19.2, 90),   # GPIO4 pull-up (10 kΩ)
    "R6": (21.2, 19.2, 90),   # S1 TX pull-up to VIO1 (4.7 kΩ)
    "R7": (23.0, 19.2, 90),   # S2 TX pull-up to VIO2 (4.7 kΩ)
}

LOGO = ("PunderWorks_Logo_10mm", 50.5, 34.0)  # front silkscreen, 10 x 7.35 mm

# (text, x, y, size mm, layer)
LABELS = [
    ("Body Controller", 10.5, 23.5, 1.2, "F.SilkS"),
    ("v1.0", 10.5, 25.3, 1.0, "F.SilkS"),
    ("SERIAL 1", 13.7, 13.0, 1.0, "F.SilkS"),
    ("SERIAL 2", 27.7, 13.0, 1.0, "F.SilkS"),
    ("3V3", 8.1, 10.3, 1.0, "F.SilkS"),
    ("5V", 18.9, 10.3, 1.0, "F.SilkS"),
    ("3V3", 22.1, 10.3, 1.0, "F.SilkS"),
    ("5V", 32.9, 10.3, 1.0, "F.SilkS"),
    ("CAN", 30.0, H - 8.5, 1.0, "F.SilkS"),
    ("TERM", 41.5, 32.25, 1.0, "F.SilkS"),
]

# Pin labels under each connector's pins, one per pin in pin order.
PIN_LABELS = {
    "J1": ["+5V", "GND"],
    "J5": ["G", "3V3", "RX", "TX"],
    "J6": ["G", "3V3", "RX", "TX"],
    "J2": ["G", "L", "H"],
    "J3": ["G", "L", "H"],
}


def mm(x, y):
    return pcbnew.VECTOR2I(pcbnew.FromMM(ORIGIN[0] + x), pcbnew.FromMM(ORIGIN[1] + y))


def to_mm(v):
    return (pcbnew.ToMM(v.x) - ORIGIN[0], pcbnew.ToMM(v.y) - ORIGIN[1])


def courtyard_box(fp):
    shape = fp.GetCourtyard(pcbnew.F_CrtYd)
    if shape.OutlineCount() == 0:
        return fp.GetBoundingBox(False)
    return shape.BBox()


def place_box(fp, x, y, rot):
    fp.SetOrientationDegrees(rot)
    fp.SetPosition(mm(0, 0))
    bb = courtyard_box(fp)
    dx = pcbnew.FromMM(ORIGIN[0] + x) - bb.GetX()
    dy = pcbnew.FromMM(ORIGIN[1] + y) - bb.GetY()
    fp.SetPosition(pcbnew.VECTOR2I(fp.GetPosition().x + dx, fp.GetPosition().y + dy))


def pad_pos(fp, number):
    return next(p for p in fp.Pads() if p.GetNumber() == number).GetPosition()


def add_text(board, text, x, y, size, layer, rot=0):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(text)
    t.SetLayer(board.GetLayerID(layer))
    t.SetPosition(mm(x, y))
    t.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(size), pcbnew.FromMM(size)))
    t.SetTextThickness(pcbnew.FromMM(size * 0.15))
    t.SetTextAngleDegrees(rot)
    if layer.startswith("B."):
        t.SetMirrored(True)
    board.Add(t)


def rect_outline(zone, x0, y0, x1, y1):
    zone.Outline().RemoveAllContours()
    zone.Outline().NewOutline()
    for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
        zone.Outline().Append(mm(x, y))


def main(path):
    board = pcbnew.LoadBoard(path)
    fps = {fp.GetReference(): fp for fp in board.GetFootprints()}
    owned = lambda r: r.startswith(("LOGO", "H"))  # noqa: E731  (holes and logo: this script's)
    synced = {r for r in fps if not owned(r)}
    placed = set(BOX) | set(CENTRE) | {"J9", "J10", "SH1", "SH2", "SH3"}
    if synced != placed:
        sys.exit(f"placement table out of step: missing {sorted(placed - synced)}, "
                 f"unplaced {sorted(synced - placed)}")

    for ref, (x, y, rot) in BOX.items():
        place_box(fps[ref], x, y, rot)
    # The top connectors' references would sit on the board edge; their labels name them.
    for ref in ("J5", "J6"):
        fps[ref].Reference().SetVisible(False)
    for ref in ("J7", "J8"):   # the 3V3/5V and SERIAL labels name the VIO jumpers
        fps[ref].Reference().SetVisible(False)
    for ref, (x, y, rot) in CENTRE.items():
        fps[ref].SetOrientationDegrees(rot)
        fps[ref].SetPosition(mm(x, y))

    # Sockets sit under the SuperMini's two rows; the shunt sits on the TERM jumper.
    u1 = fps["U1"]
    for ref, (a, b) in (("J9", ("1", "8")), ("J10", ("16", "9"))):
        pa, pb = pad_pos(u1, a), pad_pos(u1, b)
        fps[ref].SetOrientationDegrees(u1.GetOrientationDegrees())
        fps[ref].SetPosition(pcbnew.VECTOR2I((pa.x + pb.x) // 2, (pa.y + pb.y) // 2))
    # Shunts drawn on their jumpers: TERM across its two pins, VIO on 1-2 (3V3) as drawn.
    for sh, hdr in (("SH1", "J4"), ("SH2", "J7"), ("SH3", "J8")):
        p1, p2 = pad_pos(fps[hdr], "1"), pad_pos(fps[hdr], "2")
        fps[sh].SetOrientationDegrees(fps[hdr].GetOrientationDegrees())
        fps[sh].SetPosition(pcbnew.VECTOR2I((p1.x + p2.x) // 2, (p1.y + p2.y) // 2))

    # Replace what this script owns: Edge.Cuts, zones, labels, holes and the logo. Collect
    # first, then remove: KiCad's container accessors crash if read while items are removed.
    doomed = [
        d for d in board.GetDrawings()
        if d.GetLayer() == pcbnew.Edge_Cuts
        or (isinstance(d, pcbnew.PCB_TEXT) and d.GetLayerName() in ("F.Silkscreen", "B.Silkscreen"))
    ]
    doomed += [board.GetArea(i) for i in range(board.GetAreaCount())]
    doomed += [fp for fp in board.GetFootprints() if owned(fp.GetReference())]
    for item in doomed:
        board.Remove(item)

    edge = pcbnew.PCB_SHAPE(board)
    edge.SetShape(pcbnew.SHAPE_T_RECT)
    edge.SetStart(mm(0, 0))
    edge.SetEnd(mm(W, H))
    edge.SetLayer(pcbnew.Edge_Cuts)
    edge.SetWidth(pcbnew.FromMM(0.05))
    board.Add(edge)

    # M3 holes in the corners, board-only footprints (not in the KDL; the sync leaves them).
    stock = "/Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints/MountingHole.pretty"
    corners = [(HOLE_INSET, HOLE_INSET), (W - HOLE_INSET, HOLE_INSET),
               (HOLE_INSET, H - HOLE_INSET), (W - HOLE_INSET, H - HOLE_INSET)]
    for i, (x, y) in enumerate(corners, 1):
        hole = pcbnew.FootprintLoad(stock, "MountingHole_3.2mm_M3")
        hole.SetReference(f"H{i}")
        hole.SetBoardOnly(True)
        hole.Reference().SetVisible(False)
        hole.SetPosition(mm(x, y))
        board.Add(hole)

    gnd = board.FindNet("GND")
    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        z = pcbnew.ZONE(board)
        z.SetLayer(layer)
        z.SetNet(gnd)
        z.SetZoneName(f"GND {board.GetLayerName(layer)}")
        z.SetLocalClearance(pcbnew.FromMM(0.3))
        z.SetMinThickness(pcbnew.FromMM(0.25))
        z.SetThermalReliefGap(pcbnew.FromMM(0.3))
        z.SetThermalReliefSpokeWidth(pcbnew.FromMM(0.5))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        rect_outline(z, 0, 0, W, H)
        board.Add(z)

    logo = pcbnew.FootprintLoad(str(Path(path).parent / "libraries" / "BodyController.pretty"), LOGO[0])
    logo.SetReference("LOGO1")
    logo.SetPosition(mm(LOGO[1], LOGO[2]))
    board.Add(logo)

    for text, x, y, size, layer in LABELS:
        add_text(board, text, x, y, size, layer)
    for ref, names in PIN_LABELS.items():
        fp = fps[ref]
        top = to_mm(fp.GetPosition())[1] < H / 2
        for i, name in enumerate(names, 1):
            x, y = to_mm(pad_pos(fp, str(i)))
            dy, rot = (4.5 if top else -4.8), 0
            if ref == "J1":   # above the WAGO's upper pad row
                dy = -2.6
            add_text(board, name, x, y + dy, 1.0, "F.SilkS", rot)

    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(path, board)

    # Report courtyard overlaps and anything outside the outline, for the first pass.
    boxes = {r: courtyard_box(fp) for r, fp in fps.items() if r not in ("J9", "J10", "SH1", "SH2", "SH3")}
    for r, bb in sorted(boxes.items()):
        x0, y0 = to_mm(bb.GetOrigin())
        x1, y1 = to_mm(bb.GetEnd())
        if x0 < -0.01 or y0 < -0.01 or x1 > W + 0.01 or y1 > H + 0.01:
            print(f"outside: {r} ({x0:.1f},{y0:.1f})-({x1:.1f},{y1:.1f})")
    refs = sorted(boxes)
    for i, a in enumerate(refs):
        for b in refs[i + 1:]:
            if boxes[a].Intersects(boxes[b]):
                print(f"overlap: {a} / {b}")
    print(f"placed {len(placed)} footprints, outline {W} x {H} mm, 4 M3 holes, 2 GND pours")


if __name__ == "__main__":
    main(sys.argv[1])
