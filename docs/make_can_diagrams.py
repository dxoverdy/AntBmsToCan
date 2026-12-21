#!/usr/bin/env python3
"""
make_can_diagrams.py - draws the CAN wiring diagrams in this folder.

    python3 docs/make_can_diagrams.py

Writes can-sn65hvd230.svg (the v3 build's CAN board), can-mcp2515.svg (the original MCP2515 build,
still supported) and can-bus.svg (the cable, the RJ45 plug and the SMILE5's sockets) next to this
script.  If you change the CAN pins in include/pins.h, change them here too and run it again.
Plain SVG on a white background, so it reads the same in GitHub's light and dark themes.
Same look as make_pinouts.py (and AlphaRTU2TCP's diagrams).
"""
from pathlib import Path

OUT = Path(__file__).resolve().parent
FONT = "Helvetica, Arial, sans-serif"
COL = {"can": "#0057d9", "pwr": "#e4002b", "v5": "#f08c00", "gnd": "#111111", "lvl": "#6a3fb5",
       "no": "#8a8a8a"}
MUTE = "#6b6b6b"
SHIELD = "#c9ccd1"
W = 900

# The CAN pins (include/pins.h)
TWAI_TX, TWAI_RX = "GPIO4", "GPIO33"
SPI_CS, SPI_MOSI, SPI_MISO, SPI_SCK = "GPIO5", "GPIO23", "GPIO19", "GPIO18"


# ------------------------------------------------------------------ drawing helpers (as make_pinouts.py)

def esc(t):
    return t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def svg(w, h, body, label):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}" '
            f'role="img" aria-label="{esc(label)}" font-family="{FONT}">\n'
            f'<rect width="{w}" height="{h}" fill="#ffffff"/>\n{body}</svg>\n')


def text(x, y, t, size=14, fill="#111111", anchor="start", weight="400"):
    return (f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" '
            f'font-weight="{weight}">{esc(t)}</text>\n')


def lines(x, y, rows, size=13, fill="#111111", anchor="start", weight="400", gap=None):
    gap = gap or size + 4
    return "".join(text(x, y + i * gap, r, size, fill, anchor, weight) for i, r in enumerate(rows))


def wrap(t, n):
    out, cur = [], ""
    for w in t.split():
        if cur and len(cur) + 1 + len(w) > n:
            out.append(cur)
            cur = w
        else:
            cur = f"{cur} {w}" if cur else w
    return out + [cur]


def legend(y, items):
    out, x = "", 20
    for c, name in items:
        out += f'<circle cx="{x + 6}" cy="{y - 5}" r="6" fill="{COL[c]}"/>\n' + text(x + 18, y, name, 13)
        x += 34 + len(name) * 6.6
    return out


def write(name, h, body, label):
    (OUT / name).write_text(svg(W, h, body, label), encoding="utf-8")


class Sheet:
    """Wires are right-angled polylines.  Where a horizontal run crosses another wire's vertical run
    without joining it, the horizontal one hops over it, so a crossing can't be mistaken for a joint.
    A joint is always marked with a dot."""

    def __init__(self):
        self.wires, self.dots = [], []

    def wire(self, pts, c, w=3, dash=False):
        self.wires.append((pts, c, w, dash))

    def dot(self, x, y, c):
        self.dots.append((x, y, c))

    def _verts(self):
        v = []
        for i, (pts, *_rest) in enumerate(self.wires):
            for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
                if x1 == x2:
                    v.append((i, x1, min(y1, y2), max(y1, y2)))
        return v

    def check(self, name):
        """Warn about a wire ending on another wire's run with no dot (an unmarked joint)."""
        segs = [(i, a, b) for i, (pts, *_r) in enumerate(self.wires) for a, b in zip(pts, pts[1:])]
        dots = {(x, y) for x, y, _c in self.dots}
        for i, (pts, *_r) in enumerate(self.wires):
            for (px, py) in (pts[0], pts[-1]):
                for j, (x1, y1), (x2, y2) in segs:
                    if j == i or (px, py) in dots:
                        continue
                    if (x1 == x2 == px and min(y1, y2) <= py <= max(y1, y2)) or \
                       (y1 == y2 == py and min(x1, x2) <= px <= max(x1, x2)):
                        print(f"  {name}: wire {i} ends on wire {j} at {px},{py} without a dot")

    def render(self):
        verts, out = self._verts(), ""
        for i, (pts, c, w, dash) in enumerate(self.wires):
            d = f"M{pts[0][0]} {pts[0][1]}"
            for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
                if y1 == y2 and x1 != x2:
                    s = 1 if x2 > x1 else -1
                    xs = sorted({vx for j, vx, a, b in verts if j != i and a < y1 < b
                                 and min(x1, x2) + 8 < vx < max(x1, x2) - 8}, reverse=s < 0)
                    for vx in xs:
                        d += f" L{vx - 6 * s} {y1} A6 6 0 0 {1 if s > 0 else 0} {vx + 6 * s} {y1}"
                d += f" L{x2} {y2}"
            extra = ' stroke-dasharray="6 4"' if dash else ""
            out += (f'<path d="{d}" fill="none" stroke="{COL.get(c, c)}" stroke-width="{w}" '
                    f'stroke-linejoin="round"{extra}/>\n')
        for x, y, c in self.dots:
            out += f'<circle cx="{x}" cy="{y}" r="5" fill="{COL[c]}"/>\n'
        return out


def mbox(x, y, w, h, c, dash=False, fill="#ffffff"):
    extra = ' stroke-dasharray="7 5"' if dash else ""
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="6" fill="{fill}" '
            f'stroke="{COL.get(c, c)}" stroke-width="2"{extra}/>\n')


def mpin(x, y, name, side, c, size=12):
    """A module pin: a small square on the box edge, its name just inside the box."""
    out = f'<rect x="{x - 4}" y="{y - 4}" width="8" height="8" fill="{COL[c]}"/>\n'
    if side == "L":
        return out + text(x + 10, y + 4, name, size, weight="700")
    if side == "R":
        return out + text(x - 10, y + 4, name, size, anchor="end", weight="700")
    if side == "T":
        return out + text(x, y + 18, name, size, anchor="middle", weight="700")
    return out + text(x, y - 9, name, size, anchor="middle", weight="700")


def no_connect(x, y, name, side, note="leave empty"):
    """A module pin that must stay empty: grey square, a cross outside it, a grey note."""
    out = f'<rect x="{x - 4}" y="{y - 4}" width="8" height="8" fill="#ffffff" stroke="{COL["no"]}" stroke-width="1.5"/>\n'
    dx = 14 if side == "R" else -14
    out += (f'<path d="M{x + dx - 4} {y - 4}l8 8M{x + dx - 4} {y + 4}l8 -8" stroke="{COL["no"]}" '
            f'stroke-width="2"/>\n')
    if side == "R":
        out += text(x - 10, y + 4, name, 12, MUTE, "end", "700") + text(x + dx + 10, y + 4, note, 11, MUTE)
    else:
        out += text(x + 10, y + 4, name, 12, MUTE, weight="700") + text(x + dx - 10, y + 4, note, 11, MUTE, "end")
    return out


def resistor_v(x, y1, y2, c="#111"):
    return (f'<rect x="{x - 8}" y="{y1}" width="16" height="{y2 - y1}" fill="#ffffff" stroke="{c}" '
            f'stroke-width="2.5"/>\n')


def notes_box(x, y, w, title, items, chars, size=12, min_h=0):
    """A grey box of bullet points.  Returns (svg, height)."""
    rows, yy = "", y + 46
    for t in items:
        for k, ln in enumerate(wrap(t, chars)):
            rows += text(x + 14, yy, ("•  " if k == 0 else "    ") + ln, size, "#333")
            yy += size + 4
        yy += 4
    h = max(yy - y + 4, min_h)
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="8" fill="#f6f7f9" stroke="#d0d4da"/>\n'
            + text(x + 14, y + 24, title, 14, weight="700") + rows), h


def esp32(x, y, w, h, pins, sub="only the pins used here"):
    """The ESP32 as a plain box, pins on its right edge: [(y, label, colour)]."""
    b = mbox(x, y, w, h, "#111")
    b += text(x + w / 2, y - 10, "ESP32", 14, anchor="middle", weight="700")
    b += text(x + 12, y + h - 12, sub, 11, MUTE)
    for py, name, c in pins:
        b += mpin(x + w, py, name, "R", c)
    return b


def cable_end(x, y0, y1, title, pins, under):
    """The network-cable end the CAN pair goes to: pins = [(y, 'pin 4', 'blue')]."""
    b = text(x + 58, y0 - 8, title, 13, COL["can"], "middle", "700")
    b += mbox(x, y0, 116, y1 - y0, "can")
    for py, pin, colour in pins:
        b += mpin(x, py, pin, "L", "can")
        b += text(x + 50, py + 4, colour, 11, MUTE)
    b += lines(x + 58, y1 + 18, under, 11, MUTE, "middle", gap=14)
    return b


# ------------------------------------------------------------------ can-sn65hvd230.svg

def sn65hvd230():
    y_v, y_g, y_rx, y_tx = 180, 220, 260, 330           # the board's header, top to bottom
    y_l, y_h = 220, 300                                  # its screw terminal: CANL, CANH
    ex, ew = 30, 170                                     # ESP32 box
    bx, bw = 490, 220                                    # SN65HVD230 board
    pu = 350                                             # the 10k pull-up
    s = Sheet()
    b = text(20, 34, "CAN: SN65HVD230 transceiver board (3.3 V)", 20, weight="700")
    b += text(20, 58, "The v3 build's CAN connection.  Header and terminal named as printed on the board.", 13, MUTE)
    b += legend(88, [("can", "CAN"), ("pwr", "3.3V power"), ("gnd", "Ground")])

    b += esp32(ex, 130, ew, 250, [(y_v, "3V3", "pwr"), (y_g, "GND", "gnd"),
                                  (y_rx, TWAI_RX, "can"), (y_tx, TWAI_TX, "can")])
    s.wire([(ex + ew, y_v), (bx, y_v)], "pwr")
    s.wire([(ex + ew, y_g), (bx, y_g)], "gnd")
    s.wire([(ex + ew, y_rx), (bx, y_rx)], "can")
    s.wire([(ex + ew, y_tx), (bx, y_tx)], "can")
    b += text(ex + ew + 14, y_rx - 7, "← ESP32 receives", 11, COL["can"])
    b += text(ex + ew + 14, y_tx - 7, "ESP32 transmits →", 11, COL["can"])

    # 10k pull-up, GPIO4 to 3V3
    r0, r1 = 276, 314
    s.wire([(pu, y_v), (pu, r0)], "pwr", 2)
    s.wire([(pu, r1), (pu, y_tx)], "can", 2)
    s.dot(pu, y_v, "pwr")
    s.dot(pu, y_tx, "can")
    o = resistor_v(pu, r0, r1)
    o += text(pu + 14, r0 + 24, "10k", 13, weight="700")
    o += lines(pu - 110, y_tx + 24, ["10k pull-up, GPIO4 to 3V3: holds the bus", "free while the ESP32 starts (GPIO4 is",
                                     "pulled low at reset)"], 11, "#111", gap=14)

    # the board
    b += mbox(bx, 130, bw, 250, "can")                    # under the wires: its tracks are drawn on it
    o += text(bx + bw / 2, 120, "SN65HVD230 CAN board", 14, anchor="middle", weight="700")
    o += text(bx + bw / 2, 152, "TI SN65HVD230, 3.3 V", 11, MUTE, "middle")
    for py, name, c in ((y_v, "3.3V", "pwr"), (y_g, "GND", "gnd"), (y_rx, "CAN RX", "can"), (y_tx, "CAN TX", "can")):
        o += mpin(bx, py, name, "L", c)
    # 120 ohm across the terminal, and the terminal itself
    rx_ = bx + 130
    tx0 = bx + bw - 12
    s.wire([(tx0, y_l), (rx_, y_l), (rx_, y_l + 22)], "can", 2)
    s.wire([(rx_, y_h - 22), (rx_, y_h), (tx0, y_h)], "can", 2)
    o += resistor_v(rx_, y_l + 22, y_h - 22)
    o += text(rx_ - 14, (y_l + y_h) / 2 + 5, "121", 13, weight="700", anchor="end")
    o += text(tx0 - 10, y_l - 8, "CANL", 12, weight="700", anchor="end")
    o += text(tx0 - 10, y_h - 8, "CANH", 12, weight="700", anchor="end")
    o += (f'<rect x="{tx0}" y="{y_l - 22}" width="28" height="{y_h - y_l + 44}" rx="3" fill="{SHIELD}" '
          f'stroke="#555" stroke-width="1.5"/>\n')
    for py in (y_l, y_h):
        o += (f'<circle cx="{tx0 + 14}" cy="{py}" r="8" fill="#ffffff" stroke="#555" stroke-width="1.5"/>'
              f'<path d="M{tx0 + 9} {py - 5}l10 10" stroke="#555" stroke-width="2"/>\n')
    o += lines(bx + 14, y_tx + 22, ["120 Ω fitted (marked 121): keep it -", "AntBmsToCan is one end of the bus"],
               11, "#111", gap=14)

    # out to the inverter
    cx0 = 770
    s.wire([(tx0 + 28, y_l), (cx0, y_l)], "can")
    s.wire([(tx0 + 28, y_h), (cx0, y_h)], "can")
    o += cable_end(cx0, 190, 330, "Network cable", [(y_l, "pin 5", "white/blue"), (y_h, "pin 4", "blue")],
                   ["to the inverter's", "BMS socket"])

    # inverter end + notes
    y_n = 420
    inv_items = [
        "AlphaESS SMILE5: the socket labelled BMS (not its CAN/RS485 socket).  "
        "CANH = RJ45 pin 4 (blue), CANL = pin 5 (white/blue).",
        "SOFAR ME3000SP: its CAN H / CAN L, per its manual.",
        "The bus, the plug's pin numbers and a meter check: can-bus.svg."]
    note_items = [
        "CAN TX means the ESP32 transmits on it; CAN RX, the ESP32 listens on it.",
        "No 5 V and no level shifter: everything here is 3.3 V.",
        "Powered off, CANH-CANL reads about 120 Ω (the board's resistor); connected to the inverter, "
        "about 60 Ω.",
        "Firmware: CAN → Controller: Auto (the default) finds it.",
        "A dot joins wires; a hop crosses without joining."]
    hh = max(notes_box(30, y_n, 410, "", inv_items, 60)[1], notes_box(460, y_n, 410, "", note_items, 60)[1])
    inv, _ = notes_box(30, y_n, 410, "At the inverter", inv_items, 60, min_h=hh)
    nts, _ = notes_box(460, y_n, 410, "Notes", note_items, 60, min_h=hh)
    o += inv + nts
    s.check("can-sn65hvd230.svg")
    write("can-sn65hvd230.svg", y_n + hh + 20, b + s.render() + o,
          "SN65HVD230 CAN board wiring: ESP32 3V3, GND, GPIO4 to CAN TX with a 10k pull-up, GPIO33 to CAN RX; "
          "CANH and CANL to RJ45 pins 4 and 5 of the inverter's BMS socket")


# ------------------------------------------------------------------ can-mcp2515.svg

def mcp2515():
    s0, s1, s2 = 185, 220, 255                          # level shifter rows: GND, LV/HV, LV1/HV1
    y5v, ygn, ycs, yso, ysi, ysck, yint = 320, 360, 400, 440, 480, 520, 560
    ex, ew = 30, 140                                     # ESP32
    lx, lw = 270, 130                                    # level shifter
    mx, mw = 560, 160                                    # MCP2515 module
    x_so, x_hv, x_hg = 440, 480, 520                     # where the shifter's right-hand wires turn down
    s = Sheet()
    b = text(20, 34, "CAN: MCP2515 module (the original build, 5 V)", 20, weight="700")
    b += text(20, 58, "Still supported: the firmware finds an MCP2515 if one is fitted.  "
                      "Pins named as printed on each module.", 13, MUTE)
    b += legend(88, [("can", "CAN / SPI"), ("lvl", "Through the level shifter"), ("v5", "5V power"),
                     ("pwr", "3.3V power"), ("gnd", "Ground"), ("no", "Not connected")])

    b += esp32(ex, 150, ew, 420, [(s0, "GND", "gnd"), (s1, "3V3", "pwr"), (s2, SPI_MISO, "lvl"),
                                  (y5v, "5V/VIN", "v5"), (ygn, "GND", "gnd"), (ycs, SPI_CS, "can"),
                                  (ysi, SPI_MOSI, "can"), (ysck, SPI_SCK, "can")], "only the pins used")

    # level shifter
    o = text(lx + lw / 2, 128, "Level shifter", 14, anchor="middle", weight="700")
    o += text(lx + lw / 2, 144, "BSS138, 4-channel: channel 1 only", 11, MUTE, "middle")
    o += mbox(lx, 160, lw, 120, "lvl")
    for py, nm, c in ((s0, "GND", "gnd"), (s1, "LV", "pwr"), (s2, "LV1", "lvl")):
        o += mpin(lx, py, nm, "L", c)
    for py, nm, c in ((s0, "GND", "gnd"), (s1, "HV", "v5"), (s2, "HV1", "lvl")):
        o += mpin(lx + lw, py, nm, "R", c)
    o += text(lx + lw / 2, 272, "3.3V side | 5V side", 10, MUTE, "middle")
    s.wire([(ex + ew, s0), (lx, s0)], "gnd")
    s.wire([(ex + ew, s1), (lx, s1)], "pwr")
    s.wire([(ex + ew, s2), (lx, s2)], "lvl")
    s.wire([(lx + lw, s2), (x_so, s2), (x_so, yso), (mx, yso)], "lvl")
    s.wire([(lx + lw, s1), (x_hv, s1), (x_hv, y5v)], "v5")
    s.wire([(lx + lw, s0), (x_hg, s0), (x_hg, ygn)], "gnd")
    s.dot(x_hv, y5v, "v5")
    s.dot(x_hg, ygn, "gnd")

    # straight across to the MCP2515
    s.wire([(ex + ew, y5v), (mx, y5v)], "v5")
    s.wire([(ex + ew, ygn), (mx, ygn)], "gnd")
    for py in (ycs, ysi, ysck):
        s.wire([(ex + ew, py), (mx, py)], "can")

    o += text(mx + mw / 2, 262, "MCP2515 + TJA1050 module", 14, anchor="middle", weight="700")
    o += text(mx + mw / 2, 278, "8 MHz crystal, VCC 5 V", 11, MUTE, "middle")
    o += mbox(mx, 290, mw, 310, "can")
    for py, nm, c in ((y5v, "VCC", "v5"), (ygn, "GND", "gnd"), (ycs, "CS", "can"), (yso, "SO", "lvl"),
                      (ysi, "SI", "can"), (ysck, "SCK", "can")):
        o += mpin(mx, py, nm, "L", c)
    o += no_connect(mx, yint, "INT", "L", "not connected")
    y_h, y_l = 400, 440
    o += mpin(mx + mw, y_h, "CAN H", "R", "can") + mpin(mx + mw, y_l, "CAN L", "R", "can")
    # J1 termination header, jumper fitted
    jx, jy = mx + mw - 40, 568
    o += text(jx, jy - 18, "J1", 12, anchor="middle", weight="700")
    o += (f'<rect x="{jx - 16}" y="{jy - 7}" width="32" height="14" rx="3" fill="#222"/>'
          f'<rect x="{jx - 11}" y="{jy - 3}" width="6" height="6" fill="#d8b24a"/>'
          f'<rect x="{jx + 5}" y="{jy - 3}" width="6" height="6" fill="#d8b24a"/>\n')
    o += text(jx - 24, jy + 4, "bridged", 11, MUTE, "end")

    # out to the inverter
    cx0 = 770
    s.wire([(mx + mw, y_h), (cx0, y_h)], "can")
    s.wire([(mx + mw, y_l), (cx0, y_l)], "can")
    o += cable_end(cx0, 370, 470, "Network cable", [(y_h, "pin 4", "blue"), (y_l, "pin 5", "white/blue")],
                   ["to the inverter's", "BMS socket", "(as can-sn65hvd230.svg)"])

    # notes
    y_n = 630
    nts, h = notes_box(30, y_n, 840, "Notes", [
        "VCC needs a proper 5 V: the TJA1050 needs 4.75-5.25 V.  Take it from the ESP32's 5V/VIN pin.",
        f"SO is a 5 V output, so it goes through the level shifter (HV1 → LV1) to {SPI_MISO}: that protects "
        "the ESP32's 3.3 V input.  CS, SI and SCK go direct.",
        "Level shifter: HV to 5 V, LV to 3V3, GND on both sides.  Only channel 1 is used.",
        "INT is not connected.",
        "J1 bridged (jumper fitted): the link is point to point and both ends terminate.",
        "This is what the live SOFAR ME3000SP box has run since 2023.",
        "A dot joins wires; a hop crosses without joining."], 120)
    o += nts
    s.check("can-mcp2515.svg")
    write("can-mcp2515.svg", y_n + h + 20, b + s.render() + o,
          "MCP2515 module wiring: VCC to 5V, CS GPIO5, SI GPIO23, SCK GPIO18 direct, SO through a level "
          "shifter to GPIO19, INT not connected; CAN H and CAN L to the inverter")


# ------------------------------------------------------------------ can-bus.svg

T568B = [("white/orange", "#f28c28", True), ("orange", "#f28c28", False), ("white/green", "#2e9e44", True),
         ("blue", "#1f5fd6", False), ("white/blue", "#1f5fd6", True), ("green", "#2e9e44", False),
         ("white/brown", "#8b5a2b", True), ("brown", "#8b5a2b", False)]


def rj45_plug(x, y):
    """An RJ45 plug seen from the contact side, tip up, cable down; returns svg and contact x positions."""
    w, pitch = 168, 19
    x0 = x + (w - 7 * pitch) / 2
    o = (f'<path d="M{x} {y}h{w}v150h-30l-12 30h-{w - 84}l-12 -30h-30z" fill="#eef3f8" stroke="#555" '
         f'stroke-width="2" stroke-linejoin="round"/>\n')
    xs = []
    for i, (_n, c, striped) in enumerate(T568B):
        cx = x0 + i * pitch
        xs.append(cx)
        # the conductor, from the contact down into the cable
        if striped:
            o += (f'<rect x="{cx - 5}" y="{y + 34}" width="10" height="120" fill="#ffffff" stroke="{c}" stroke-width="1.5"/>'
                  f'<line x1="{cx}" y1="{y + 34}" x2="{cx}" y2="{y + 154}" stroke="{c}" stroke-width="4" '
                  f'stroke-dasharray="8 8"/>\n')
        else:
            o += f'<rect x="{cx - 5}" y="{y + 34}" width="10" height="120" fill="{c}" stroke="{c}" stroke-width="1.5"/>\n'
        # the gold contact at the tip
        o += f'<rect x="{cx - 5}" y="{y + 6}" width="10" height="22" rx="1" fill="#d8b24a" stroke="#9a7a20"/>\n'
        o += text(cx, y - 8, str(i + 1), 13, COL["can"] if i in (3, 4) else "#111", "middle", "700")
    # the cable leaving the plug
    o += (f'<rect x="{x + 50}" y="{y + 180}" width="{w - 100}" height="34" fill="#9aa3ad" stroke="#555" '
          f'stroke-width="1.5"/>\n')
    return o, xs


def can_bus():
    b = text(20, 34, "CAN: the cable, the plug and a meter check", 20, weight="700")
    b += text(20, 58, "How the CAN pair runs, which RJ45 pins it uses, and how to check it with a multimeter.", 13, MUTE)

    # ---- 1: topology
    b += text(20, 100, "1.  One cable, a terminator at each end", 16, weight="700")
    yh, yl = 170, 240
    s = Sheet()
    lx, rx = 40, 650
    bw = 210
    b += mbox(lx, 130, bw, 150, "can") + mbox(rx, 130, bw, 150, "can")   # under the wires
    o = text(lx + bw / 2, 122, "AntBmsToCan", 14, anchor="middle", weight="700")
    o += text(rx + bw / 2, 122, "Inverter", 14, anchor="middle", weight="700")
    r_l, r_r = lx + 70, rx + bw - 70
    for rx_, side in ((r_l, 1), (r_r, -1)):
        s.wire([(rx_, yh), (rx_, yh + 16)], "can", 2)
        s.wire([(rx_, yl - 16), (rx_, yl)], "can", 2)
        o += resistor_v(rx_, yh + 16, yl - 16)
        tx = rx_ + 16 * side
        o += text(tx, (yh + yl) / 2 + 5, "120 Ω", 13, weight="700", anchor="start" if side > 0 else "end")
    s.wire([(r_l, yh), (r_r, yh)], "can")
    s.wire([(r_l, yl), (r_r, yl)], "can")
    s.dot(r_l, yh, "can")
    s.dot(r_l, yl, "can")
    s.dot(r_r, yh, "can")
    s.dot(r_r, yl, "can")
    o += text(lx + 14, yh - 8, "CAN H", 12, weight="700")
    o += text(lx + 14, yl + 18, "CAN L", 12, weight="700")
    o += text(rx + bw - 14, yh - 8, "CAN H", 12, weight="700", anchor="end")
    o += text(rx + bw - 14, yl + 18, "CAN L", 12, weight="700", anchor="end")
    o += text(lx + bw / 2, 272, "on the CAN board / module", 11, MUTE, "middle")
    o += text(rx + bw / 2, 272, "built in", 11, MUTE, "middle")
    mid = (lx + bw + rx) / 2
    o += text(mid, yh - 10, "CAN H: pin 4, blue", 12, COL["can"], "middle", "700")
    o += text(mid, yl + 20, "CAN L: pin 5, white/blue", 12, COL["can"], "middle", "700")
    o += text(mid, (yh + yl) / 2 - 2, "one twisted pair", 12, MUTE, "middle")
    o += text(mid, (yh + yl) / 2 + 13, "of a network cable", 12, MUTE, "middle")
    o += text(450, 306, "Terminated once at each end: about 60 Ω across H-L with everything off.  "
                        "Don't join other devices into this cable.", 13, "#111", "middle", "700")

    # ---- 2: the plug and the SMILE5's sockets
    y2 = 350
    b += f'<line x1="20" y1="{y2 - 20}" x2="880" y2="{y2 - 20}" stroke="#d0d4da" stroke-width="1"/>\n'
    b += text(20, y2 + 10, "2.  The RJ45 plug (T568B colours) and the SMILE5's sockets", 16, weight="700")
    px, py = 40, y2 + 64
    plug, xs = rj45_plug(px, py)
    o += plug
    # colour list beside the plug
    lx0 = px + 190
    for i, (name, _c, _s) in enumerate(T568B):
        yy = py + 10 + i * 20
        can = i in (3, 4)
        o += text(lx0, yy, f"{i + 1}  {name}", 12, COL["can"] if can else "#333", weight="700" if can else "400")
        if can:
            o += text(lx0 + 96, yy, "CAN H" if i == 3 else "CAN L", 12, COL["can"], weight="700")
    o += lines(px, py + 240, ["Plug with its clip at the back, contacts facing", "you, cable hanging down: pin 1 on the left.",
                              "Looking into a socket with its clip slot at", "the bottom: pin 1 on the left too."],
               12, "#111", gap=16)

    # SMILE5 sockets
    tx0 = 400
    o += text(tx0, py - 26, "Bench SMILE5's sockets, left to right", 13, weight="700")
    sw, sg = 88, 8
    for i, nm in enumerate(("DRED", "METER", "LAN", "BMS", "CAN/RS485")):
        x = tx0 + i * (sw + sg)
        c = "can" if nm == "BMS" else "#8a8a8a"
        o += mbox(x, py - 14, sw, 40, c, fill="#eef4ff" if nm == "BMS" else "#ffffff")
        o += text(x + sw / 2, py + 11, nm, 12, COL["can"] if nm == "BMS" else "#333", "middle", "700")
    o += text(tx0 + 3 * (sw + sg) + sw / 2, py + 44, "AntBmsToCan", 11, COL["can"], "middle", "700")
    o += text(tx0 + 4 * (sw + sg) + sw / 2, py + 44, "AlphaRTU2TCP", 11, MUTE, "middle")

    # pin table
    ty = py + 84
    cols = [tx0, tx0 + 130, tx0 + 220, tx0 + 310, tx0 + 400]
    o += text(tx0, ty - 4, "The two sockets that use the blue pair (manual 6.6.3):", 12, MUTE)
    for c, h in zip(cols, ("Socket", "pin 2", "pin 4", "pin 5", "pin 7")):
        o += text(c, ty + 20, h, 12, MUTE, weight="700")
    o += f'<line x1="{tx0}" y1="{ty + 28}" x2="{tx0 + 480}" y2="{ty + 28}" stroke="#d0d4da"/>\n'
    r1 = ty + 50
    o += text(cols[0], r1, "BMS", 13, COL["can"], weight="700")
    for c, v, can in zip(cols[1:], ("RS485_A4", "CAN1_H", "CAN1_L", "RS485_B4"), (0, 1, 1, 0)):
        o += text(c, r1, v, 13, COL["can"] if can else "#333", weight="700" if can else "400")
    r2 = r1 + 30
    o += text(cols[0], r2, "CAN/RS485", 13, "#333", weight="700")
    o += text(cols[0], r2 + 15, "(manual: RS485)", 11, MUTE)
    for c, v in zip(cols[1:], ("-", "RS485_B", "RS485_A", "-")):
        o += text(c, r2, v, 13, "#333")
    o += text(cols[1], r2 + 15, "AlphaRTU2TCP's Modbus socket", 11, MUTE)
    o += f'<line x1="{tx0}" y1="{r2 + 26}" x2="{tx0 + 480}" y2="{r2 + 26}" stroke="#d0d4da"/>\n'
    o += text(tx0, r2 + 48, "No ground pin on any of them.  Same blue pair, different job:", 12, "#333")
    o += text(tx0, r2 + 64, "AntBmsToCan goes in BMS, not CAN/RS485.", 12, "#333", weight="700")

    # ---- meter check
    y3 = py + 330
    mc, h = notes_box(20, y3, 860, "Meter check at the SMILE5's BMS socket, pins 4 and 5", [
        "SMILE5 off: about 120 Ω between pins 4 and 5 (its own terminator).",
        "SMILE5 on: about 0 V between them while idle.  An RS485 pair shows a few volts: wrong socket or wrong pair.",
        "Everything connected, everything off: about 60 Ω (both terminators, 120 Ω in parallel with 120 Ω)."], 130)
    o += mc
    s.check("can-bus.svg")
    write("can-bus.svg", y3 + h + 20, b + s.render() + o,
          "CAN bus: one twisted pair with a 120 ohm terminator at each end; RJ45 T568B pin colours with CAN H on "
          "pin 4 (blue) and CAN L on pin 5 (white/blue); the SMILE5's BMS and CAN/RS485 socket pinouts; meter check")


sn65hvd230()
mcp2515()
can_bus()
print("Wrote can-sn65hvd230.svg, can-mcp2515.svg, can-bus.svg")
