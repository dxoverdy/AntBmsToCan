#!/usr/bin/env python3
"""
make_pinouts.py - draws the board diagrams in this folder from the pin lists below.

    python3 docs/make_pinouts.py

Writes pinout-30pin.svg, pinout-38pin.svg, wiring-30pin.svg and wiring-38pin.svg next to this script.
(The CAN close-ups - can-sn65hvd230.svg, can-mcp2515.svg, can-bus.svg - come from make_can_diagrams.py.)
If you change include/pins.h, change the lists here to match and run it again.
Plain SVG on a white background, so it reads the same in GitHub's light and dark themes.
Started from AlphaRTU2TCP's make_pinouts.py: same boards, same OLED and keypad pins, same look.
"""
from pathlib import Path

OUT = Path(__file__).resolve().parent
FONT = "Helvetica, Arial, sans-serif"
COL = {"can": "#0057d9", "mcp": "#7393c9", "bms": "#d14900", "oled": "#b0127a", "nav": "#00806a",
       "pwr": "#e4002b", "v5": "#f08c00", "gnd": "#111111", "no": "#8a8a8a"}
MUTE = "#6b6b6b"
BOARD = "#1d3557"
SHIELD = "#c9ccd1"
HOLLOW = ("no", "mcp", "v5")          # pins drawn as open rings: unused, MCP2515 build only, optional 5V in
MCP_REF = "can-mcp2515.svg"

# Each pin: (board label, GPIO number or "", colour key, where it goes, note)
# Top to bottom, as seen from above with the USB socket at the bottom.
DEVKIT_30_LEFT = [
    ("EN", "", "no", "Don't connect", "reset button"),
    ("VP", "36", "no", "Spare", "input only"),
    ("VN", "39", "no", "Spare", "input only"),
    ("D34", "34", "no", "Spare", "input only"),
    ("D35", "35", "no", "Spare", "input only"),
    ("D32", "32", "nav", "Keypad UP", ""),
    ("D33", "33", "can", "SN65HVD230 CAN RX", ""),
    ("D25", "25", "nav", "Keypad DWN", ""),
    ("D26", "26", "nav", "Keypad LFT", ""),
    ("D27", "27", "nav", "Keypad RHT", ""),
    ("D14", "14", "nav", "Keypad MID", ""),
    ("D12", "12", "nav", "Keypad SET", "switch to COM only"),
    ("D13", "13", "no", "Run enable", "optional, normally not connected"),
    ("GND", "", "gnd", "Ground", "keypad COM"),
    ("VIN", "", "v5", "5V in", "instead of USB, never both"),
]
DEVKIT_30_RIGHT = [
    ("D23", "23", "mcp", "MCP2515 SI (MOSI)", "MCP2515 build only"),
    ("D22", "22", "oled", "OLED SCL", ""),
    ("TX0", "1", "no", "USB serial", "leave"),
    ("RX0", "3", "no", "USB serial", "leave"),
    ("D21", "21", "oled", "OLED SDA", ""),
    ("D19", "19", "mcp", "MCP2515 SO (MISO)", "build only, via shifter"),
    ("D18", "18", "mcp", "MCP2515 SCK", "MCP2515 build only"),
    ("D5", "5", "mcp", "MCP2515 CS", "MCP2515 build only"),
    ("TX2", "17", "bms", "BMS RX, via 3.5k", "only without the ANT display"),
    ("RX2", "16", "bms", "BMS TX, via 3.5k", ""),
    ("D4", "4", "can", "SN65HVD230 CAN TX", "+ 10k pull-up to 3V3"),
    ("D2", "2", "no", "On-board LED", "leave"),
    ("D15", "15", "nav", "Keypad RST (Back)", "switch to COM only"),
    ("GND", "", "gnd", "Ground", "SN65HVD230, OLED, BMS"),
    ("3V3", "", "pwr", "3.3V out", "SN65HVD230, OLED, 10k"),
]

DEVKIT_38_LEFT = [
    ("3V3", "", "pwr", "3.3V out", "SN65HVD230, OLED, 10k"),
    ("EN", "", "no", "Don't connect", "reset button"),
    ("VP", "36", "no", "Spare", "input only"),
    ("VN", "39", "no", "Spare", "input only"),
    ("34", "34", "no", "Spare", "input only"),
    ("35", "35", "no", "Spare", "input only"),
    ("32", "32", "nav", "Keypad UP", ""),
    ("33", "33", "can", "SN65HVD230 CAN RX", ""),
    ("25", "25", "nav", "Keypad DWN", ""),
    ("26", "26", "nav", "Keypad LFT", ""),
    ("27", "27", "nav", "Keypad RHT", ""),
    ("14", "14", "nav", "Keypad MID", ""),
    ("12", "12", "nav", "Keypad SET", "switch to COM only"),
    ("GND", "", "gnd", "Ground", "keypad COM"),
    ("13", "13", "no", "Run enable", "optional, normally not connected"),
    ("SD2", "9", "no", "Flash chip", "never use"),
    ("SD3", "10", "no", "Flash chip", "never use"),
    ("CMD", "11", "no", "Flash chip", "never use"),
    ("5V", "", "v5", "5V in", "instead of USB, never both"),
]
DEVKIT_38_RIGHT = [
    ("GND", "", "gnd", "Ground", "spare: not needed"),
    ("23", "23", "mcp", "MCP2515 SI (MOSI)", "MCP2515 build only"),
    ("22", "22", "oled", "OLED SCL", ""),
    ("TX", "1", "no", "USB serial", "leave"),
    ("RX", "3", "no", "USB serial", "leave"),
    ("21", "21", "oled", "OLED SDA", ""),
    ("GND", "", "gnd", "Ground", "SN65HVD230, OLED, BMS"),
    ("19", "19", "mcp", "MCP2515 SO (MISO)", "build only, via shifter"),
    ("18", "18", "mcp", "MCP2515 SCK", "MCP2515 build only"),
    ("5", "5", "mcp", "MCP2515 CS", "MCP2515 build only"),
    ("17", "17", "bms", "BMS RX, via 3.5k", "only without the ANT display"),
    ("16", "16", "bms", "BMS TX, via 3.5k", ""),
    ("4", "4", "can", "SN65HVD230 CAN TX", "+ 10k pull-up to 3V3"),
    ("0", "0", "no", "BOOT button", "leave"),
    ("2", "2", "no", "Status LED", "leave (LED if fitted)"),
    ("15", "15", "nav", "Keypad RST (Back)", "switch to COM only"),
    ("SD1", "8", "no", "Flash chip", "never use"),
    ("SD0", "7", "no", "Flash chip", "never use"),
    ("CLK", "6", "no", "Flash chip", "never use"),
]

TITLE_30 = "ESP32 DevKit V1, 30-pin (USB-C or micro-USB)"
TITLE_38 = "ESP32 DevKitC-style, 38-pin"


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


def dashed(gp, c):
    """Wires that are optional or belong to the other build are drawn dashed."""
    return c in HOLLOW or gp == "17"


def wire(x1, y1, x2, y2, c, dash=False):
    extra = ' stroke-dasharray="3 4"' if c == "no" else (' stroke-dasharray="7 5"' if dash else "")
    width = 1.5 if c == "no" else 3
    return f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{COL[c]}" stroke-width="{width}"{extra}/>\n'


LEGEND = [("can", "CAN (SN65HVD230)"), ("mcp", "MCP2515 build only"), ("bms", "ANT BMS link"), ("oled", "OLED"),
          ("nav", "Keypad"), ("pwr", "3.3V"), ("v5", "5V"), ("gnd", "Ground"), ("no", "Leave empty")]


def legend(y):
    out, x = "", 20
    for c, name in LEGEND:
        if c in ("mcp", "v5"):
            out += f'<circle cx="{x + 6}" cy="{y - 5}" r="5" fill="#ffffff" stroke="{COL[c]}" stroke-width="2.5"/>\n'
        else:
            out += f'<circle cx="{x + 6}" cy="{y - 5}" r="6" fill="{COL[c]}"/>\n'
        out += text(x + 18, y, name, 13)
        x += 30 + len(name) * 7.2
    return out


def pin_dot(px, y, c):
    fill = "#ffffff" if c in HOLLOW else COL[c]
    ring = "#ffffff" if c == "gnd" else COL[c]
    return (f'<circle cx="{px}" cy="{y}" r="7" fill="{fill}" stroke="{ring}" stroke-width="2"/>\n'
            f'<circle cx="{px}" cy="{y}" r="2.5" fill="{BOARD}"/>\n')


# ------------------------------------------------------------------ pinout-30pin.svg / pinout-38pin.svg

def board(title, left, right, path):
    W = 1140
    n = max(len(left), len(right))
    y0, dy, bx, bw = 210, 34, 430, 240
    last = y0 + (n - 1) * dy
    btm = last + 60
    h = btm + 70
    b = text(20, 34, title, 20, weight="700")
    b += text(20, 58, "Seen from above: components up, aerial at the top, USB at the bottom.  "
                      "Every pin, and what it connects to in AntBmsToCan.", 13, MUTE)
    b += legend(88)
    b += f'<rect x="{bx}" y="110" width="{bw}" height="{btm - 110}" rx="10" fill="{BOARD}"/>\n'
    b += f'<rect x="470" y="122" width="160" height="62" rx="4" fill="{SHIELD}"/>\n'
    b += '<path d="M496 132h18v18h18v-18h18v18h18v-18h18v18h18v-18h4" fill="none" stroke="#3a3f47" stroke-width="3"/>\n'
    b += text(550, 176, "ESP-WROOM-32", 12, "#2a2e35", "middle", "700")
    b += f'<rect x="515" y="{btm - 26}" width="70" height="44" rx="4" fill="{SHIELD}"/>\n'
    b += text(550, btm + 2, "USB", 12, "#2a2e35", "middle", "700")
    for side, pins in ((-1, left), (1, right)):
        L = side < 0
        for i, (silk, gp, c, dev, note) in enumerate(pins):
            y = y0 + i * dy
            px = bx + 16 if L else bx + bw - 16
            wx = 360 if L else 740
            b += wire(px, y, wx, y, c, dashed(gp, c))
            b += pin_dot(px, y, c)
            b += text(px + 14 if L else px - 14, y + 4, silk, 12, "#ffffff", "start" if L else "end", "700")
            if gp:
                b += text(wx + 6 if L else wx - 6, y - 6, f"GPIO{gp}", 10, MUTE, "start" if L else "end")
            dev_t = f'<tspan fill="{COL[c]}" font-weight="700">{esc(dev)}</tspan>'
            note_t = f'<tspan fill="{MUTE}" font-size="12">{esc(note)}</tspan>' if note else ""
            parts = f"{note_t}  {dev_t}" if L and note else (f"{dev_t}  {note_t}" if note else dev_t)
            b += (f'<text x="{350 if L else 750}" y="{y + 5}" font-size="14" '
                  f'text-anchor="{"end" if L else "start"}">{parts}</text>\n')
    foot = ("Dashed: optional (GPIO17 only without the ANT display; 5V in only instead of USB) or the MCP2515 "
            f"build only ({MCP_REF}).  Wiring: {path.replace('pinout', 'wiring')}.")
    b += text(20, h - 22, foot, 12, MUTE)
    (OUT / path).write_text(svg(W, h, b, title + " with each pin labelled with where it connects"))


# ------------------------------------------------------------------ shared drawing pieces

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
            extra = ' stroke-dasharray="7 5"' if dash else ""
            out += (f'<path d="{d}" fill="none" stroke="{COL.get(c, c)}" stroke-width="{w}" '
                    f'stroke-linejoin="round"{extra}/>\n')
        for x, y, c in self.dots:
            out += f'<circle cx="{x}" cy="{y}" r="5" fill="{COL[c]}"/>\n'
        return out


def mbox(x, y, w, h, c, dash=False):
    extra = ' stroke-dasharray="7 5"' if dash else ""
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="6" fill="#ffffff" '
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


def resistor_v(x, y1, y2, c="#111"):
    return (f'<rect x="{x - 8}" y="{y1}" width="16" height="{y2 - y1}" fill="#ffffff" stroke="{c}" '
            f'stroke-width="2.5"/>\n')


def resistor_h(xc, y, c="#111", w=40):
    return (f'<rect x="{xc - w / 2}" y="{y - 8}" width="{w}" height="16" fill="#ffffff" stroke="{c}" '
            f'stroke-width="2.5"/>\n')


def notes_cols(x, y, w, title, cols, chars):
    """A grey box of bullet points in columns.  Returns (svg, height)."""
    colw = (w - 28) / len(cols)
    rows, bottom = "", y
    for k, items in enumerate(cols):
        yy = y + 46
        for t in items:
            for j, ln in enumerate(wrap(t, chars)):
                rows += text(x + 14 + k * colw, yy, ("•  " if j == 0 else "    ") + ln, 12, "#333")
                yy += 16
            yy += 4
        bottom = max(bottom, yy)
    h = bottom - y + 6
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="8" fill="#f6f7f9" stroke="#d0d4da"/>\n'
            + text(x + 14, y + 24, title, 14, weight="700") + rows), h


# ------------------------------------------------------------------ wiring-30pin.svg / wiring-38pin.svg

W_WIRING = 1500
DY = 44                          # pin pitch on the drawing
Y0 = 300                         # first pin row
BX, BW = 520, 320                # ESP32 board
PL, PR = BX + 16, BX + BW - 16   # left / right pin centres
USB_X = BX + BW / 2
NAV_X, NAV_W = 150, 180          # keypad
GP33_X = 480                     # GPIO33 runs down the left of the board, then under it
NAV_RISE = 850                   # where the keypad's RST wire comes up to GPIO15
X_T = 875                        # CAN TX (GPIO4) comes down here
X_P = 905                        # the 10k pull-up
X_R = 950                        # CAN RX comes up here (38-pin)
X_G, X_V = 990, 1015             # the SN65HVD230's GND and 3.3V come down here
XM, WM = 1045, 180               # right-hand column: OLED, SN65HVD230
SN_W = 230                       # SN65HVD230 board width
BMS_X, BMS_W = 1100, 200         # ANT BMS end of the cable
BMS_GX = BMS_X + BMS_W - 30      # its GND pin, on the bottom edge
RES_X = 965                      # the 3.5k resistors in the BMS lines
RAIL_G, RAIL_V = 1440, 1465      # GND / 3V3 rails down the right-hand side
SN_PITCH = 30


def in_board_note(silk, gp, c, dev):
    if c == "mcp":
        return f"GPIO{gp}"
    if c not in ("no", "v5"):
        if gp in ("12", "15"):
            return f"GPIO{gp}, switch only"
        if silk == "GND" and "spare" in dev:
            return "not needed"
        return f"GPIO{gp}" if gp else ""
    if c == "v5":
        return "5V in, or USB ¹"
    if silk == "EN":
        return "don't connect"
    if gp in ("36", "39", "34", "35"):
        return f"GPIO{gp} spare"
    if gp in ("1", "3"):
        return "USB serial"
    if gp == "2":
        return "LED, leave"
    if gp == "0":
        return "BOOT, leave"
    if gp == "13":
        return "run enable, opt."
    if gp in ("6", "7", "8", "9", "10", "11"):
        return "flash: never"
    return ""


def esp_board(left, right):
    n = max(len(left), len(right))
    top, btm = Y0 - 110, Y0 + (n - 1) * DY + 60
    cx = USB_X
    bg = f'<rect x="{BX}" y="{top}" width="{BW}" height="{btm - top}" rx="10" fill="{BOARD}"/>\n'
    bg += f'<rect x="{cx - 80}" y="{top + 12}" width="160" height="62" rx="4" fill="{SHIELD}"/>\n'
    bg += (f'<path d="M{cx - 54} {top + 22}h18v18h18v-18h18v18h18v-18h18v18h18v-18h4" fill="none" '
           f'stroke="#3a3f47" stroke-width="3"/>\n')
    bg += text(cx, top + 66, "ESP-WROOM-32", 12, "#2a2e35", "middle", "700")
    bg += f'<rect x="{cx - 35}" y="{btm - 26}" width="70" height="44" rx="4" fill="{SHIELD}"/>\n'
    bg += text(cx, btm + 2, "USB", 12, "#2a2e35", "middle", "700")
    b = ""
    for L, pins in ((True, left), (False, right)):
        for i, (silk, gp, c, dev, note) in enumerate(pins):
            y = Y0 + i * DY
            px = PL if L else PR
            b += pin_dot(px, y, c)
            b += text(px + 14 if L else px - 14, y + 4, silk, 12, "#ffffff", "start" if L else "end", "700")
            nt = in_board_note(silk, gp, c, note)
            if nt:
                b += text(px + 48 if L else px - 48, y + 4, nt, 11,
                          "#8f9bb0" if c in HOLLOW else "#c8d2e0", "start" if L else "end")
    return bg, b, btm


def find(pins, gp=None, silk=None):
    hits = [Y0 + i * DY for i, p in enumerate(pins) if (gp is not None and p[1] == gp) or (silk and p[0] == silk)]
    assert hits, (gp, silk)
    return hits


def wiring(title, left, right, path):
    p38 = left[0][0] == "3V3"          # 38-pin: 3V3 is the first left pin; 30-pin: the last right pin
    L = lambda gp: find(left, gp)[0]
    R = lambda gp: find(right, gp)[0]
    s = Sheet()
    o = ""                                     # things drawn over the wires

    r_scl, r_sda, r_tx2, r_rx2, r_tx, r_bk = R("22"), R("21"), R("17"), R("16"), R("4"), R("15")
    l_up, l_dwn, l_lft, l_rht, l_mid, l_set = L("32"), L("25"), L("26"), L("27"), L("14"), L("12")
    l_rx, l_13 = L("33"), L("13")
    l_gnd = find(left, silk="GND")[0]
    board_bg, pins, bbtm = esp_board(left, right)

    # ---- MCP2515 pins: not wired in this build
    for silk, gp, c, dev, _n in right:
        if c == "mcp":
            y = R(gp)
            o += wire(PR + 8, y, PR + 30, y, "mcp", True)
            o += text(PR + 36, y + 4, f"{dev}: MCP2515 build only, see {MCP_REF}", 11, COL["mcp"])

    # ---- OLED, straight across
    o_top, o_bot = r_scl - 22, r_sda + 22
    o_r = XM + WM
    y_ov, y_og = o_top + 28, o_top + 54
    o += mbox(XM, o_top, WM, o_bot - o_top, "oled")
    s.wire([(PR, r_scl), (XM, r_scl)], "oled")
    s.wire([(PR, r_sda), (XM, r_sda)], "oled")
    o += mpin(XM, r_scl, "SCL", "L", "oled") + mpin(XM, r_sda, "SDA", "L", "oled")
    o += mpin(o_r, y_ov, "VCC", "R", "pwr") + mpin(o_r, y_og, "GND", "R", "gnd")
    o += text(XM + 80, (o_top + o_bot) / 2 + 8, "OLED", 15, COL["oled"], "middle", "700")
    o += text(XM + 80, (o_top + o_bot) / 2 + 24, "1.3\" SH1106, I2C", 11, MUTE, "middle")

    # ---- ANT BMS link, straight across through the two 3.5k resistors
    b_top, b_bot = r_tx2 - 25, r_rx2 + 26
    o += mbox(BMS_X, b_top, BMS_W, b_bot - b_top, "bms")
    s.wire([(PR, r_tx2), (BMS_X, r_tx2)], "bms", dash=True)
    s.wire([(PR, r_rx2), (BMS_X, r_rx2)], "bms")
    o += mpin(BMS_X, r_tx2, "RX", "L", "bms") + mpin(BMS_X, r_rx2, "TX", "L", "bms")
    o += mpin(BMS_GX, b_bot, "GND", "B", "gnd")
    o += text(BMS_X + 110, b_top + 24, "ANT BMS", 15, COL["bms"], "middle", "700")
    o += text(BMS_X + 110, b_top + 40, "UART / display port", 11, MUTE, "middle")
    for y in (r_tx2, r_rx2):
        o += resistor_h(RES_X, y) + text(RES_X, y - 13, "3.5k", 11, weight="700", anchor="middle")
    o += lines(XM, b_bot + 20, ["Dashed: GPIO17 → BMS RX only when the", "ANT BMS has no display (3-core cable).",
                                "With the display: 2-core, GND + BMS TX."], 11, "#333", gap=14)

    # ---- SN65HVD230 board
    sn_top = (940 if not p38 else 930)
    y_v, y_g, y_r, y_t = (sn_top + 25 + k * SN_PITCH for k in range(4))
    sn_bot = y_t + 25
    y_l, y_h = (y_v + y_g) / 2, (y_r + y_t) / 2
    o += mbox(XM, sn_top, SN_W, sn_bot - sn_top, "can")
    for py, name, c in ((y_v, "3.3V", "pwr"), (y_g, "GND", "gnd"), (y_r, "CAN RX", "can"), (y_t, "CAN TX", "can")):
        o += mpin(XM, py, name, "L", c)
    tx0 = XM + SN_W - 14                         # screw terminal, on the right-hand edge
    o += text(XM + 118, sn_top + 22, "SN65HVD230", 14, COL["can"], "middle", "700")
    o += text(XM + 118, sn_top + 38, "CAN board, 3.3V", 11, MUTE, "middle")
    o += lines(XM + 118, sn_top + 66, ["120 Ω (121)", "fitted: keep it"], 11, "#111", "middle", "700", gap=14)
    o += text(tx0 - 8, y_l + 4, "CANL", 12, weight="700", anchor="end")
    o += text(tx0 - 8, y_h + 4, "CANH", 12, weight="700", anchor="end")
    o += (f'<rect x="{tx0}" y="{y_l - 20}" width="28" height="{y_h - y_l + 40}" rx="3" fill="{SHIELD}" '
          f'stroke="#555" stroke-width="1.5"/>\n')
    for py in (y_l, y_h):
        o += (f'<circle cx="{tx0 + 14}" cy="{py}" r="8" fill="#ffffff" stroke="#555" stroke-width="1.5"/>'
              f'<path d="M{tx0 + 9} {py - 5}l10 10" stroke="#555" stroke-width="2"/>\n')
    # out to the inverter: network cable end
    cx0, cw = tx0 + 28 + 36, 116
    s.wire([(tx0 + 28, y_l), (cx0, y_l)], "can")
    s.wire([(tx0 + 28, y_h), (cx0, y_h)], "can")
    o += text(cx0 + cw / 2, y_l - 30, "Network cable", 13, COL["can"], "middle", "700")
    o += mbox(cx0, y_l - 22, cw, y_h - y_l + 44, "can")
    for py, pin, colour in ((y_l, "pin 5", "white/blue"), (y_h, "pin 4", "blue")):
        o += mpin(cx0, py, pin, "L", "can") + text(cx0 + 50, py + 4, colour, 11, MUTE)
    o += lines(XM, sn_bot + 22, ["To the inverter's battery socket.  SMILE5: the socket labelled BMS,",
                                 "not CAN/RS485 (CAN H = pin 4 blue, CAN L = pin 5 white/blue).",
                                 "SOFAR ME3000SP: CAN H / CAN L per the inverter's manual."], 11, "#333", gap=14)

    # CAN TX: GPIO4 down to the bottom pin, with the 10k pull-up to 3.3V
    s.wire([(PR, r_tx), (X_T, r_tx), (X_T, y_t), (XM, y_t)], "can")
    y_pu = y_v + 15                              # where the pull-up joins CAN TX

    # ---- keypad on the left
    l_rst = max(l_gnd, l_13) + DY
    n_top, n_bot = l_up - 30, l_rst + 26
    nx = NAV_X + NAV_W
    o += mbox(NAV_X, n_top, NAV_W, n_bot - n_top, "nav")
    o += lines(NAV_X + 12, n_top + 24, ["Keypad, 8-pin"], 13, COL["nav"], weight="700", gap=16)
    o += lines(NAV_X + 12, n_top + 84, ["5-way joystick", "+ SET and RST", "", "plain switches", "to COM:",
                                        "no resistors,", "no VCC pin"], 11, MUTE, gap=14)
    for y, nm in ((l_up, "UP"), (l_dwn, "DWN"), (l_lft, "LFT"), (l_rht, "RHT"), (l_mid, "MID"), (l_set, "SET")):
        s.wire([(nx, y), (PL, y)], "nav")
        o += mpin(nx, y, nm, "R", "nav")
    s.wire([(nx, l_gnd), (PL, l_gnd)], "gnd")
    o += mpin(nx, l_gnd, "COM", "R", "gnd")
    o += mpin(nx, l_rst, "RST", "R", "nav")

    # ---- under the board: GPIO33 to CAN RX, keypad RST to GPIO15, and the USB cable
    chg_top = bbtm + (150 if not p38 else 100)
    s.wire([(USB_X, bbtm + 18), (USB_X, chg_top)], "#555555", 6)
    if not p38:
        y_r33 = y_r                               # straight in to CAN RX
        s.wire([(PL, l_rx), (GP33_X, l_rx), (GP33_X, y_r), (XM, y_r)], "can")
        ych2 = sn_bot + 16
    else:
        y_r33 = bbtm + 48
        s.wire([(PL, l_rx), (GP33_X, l_rx), (GP33_X, y_r33), (X_R, y_r33), (X_R, y_r), (XM, y_r)], "can")
        ych2 = y_r33 + 25
    s.wire([(nx, l_rst), (nx + 40, l_rst), (nx + 40, ych2), (NAV_RISE, ych2), (NAV_RISE, r_bk), (PR, r_bk)], "nav")
    o += text(GP33_X + 10, y_r33 - 6, "GPIO33 → SN65HVD230 CAN RX", 11, COL["can"], weight="700")
    o += text(nx + 50, ych2 - 6, "keypad RST → GPIO15 (Back)", 11, COL["nav"], weight="700")
    o += mbox(USB_X - 90, chg_top, 180, 42, "v5")
    o += text(USB_X, chg_top + 18, "5V USB phone charger", 12, weight="700", anchor="middle")
    o += text(USB_X, chg_top + 33, "floats: no earth", 11, MUTE, "middle")
    o += text(USB_X + 10, bbtm + 36, "USB cable", 11, MUTE)

    # ---- power
    if not p38:
        # 30-pin: GND and 3V3 are the last two right-hand pins: run them right, then up the rails
        y_g0, y_v0 = find(right, silk="GND")[-1], find(right, silk="3V3")[0]
        s.wire([(PR, y_g0), (RAIL_G, y_g0), (RAIL_G, y_og), (o_r, y_og)], "gnd", 4)
        s.wire([(PR, y_v0), (RAIL_V, y_v0), (RAIL_V, y_ov), (o_r, y_ov)], "pwr", 4)
        s.wire([(X_G, y_g0), (X_G, y_g), (XM, y_g)], "gnd")
        s.dot(X_G, y_g0, "gnd")
        s.wire([(X_V, y_v0), (X_V, y_v), (XM, y_v)], "pwr")
        s.dot(X_V, y_v0, "pwr")
        s.wire([(BMS_GX, b_bot), (BMS_GX, y_g0)], "gnd")
        s.dot(BMS_GX, y_g0, "gnd")
        pu_top = y_v0
        o += text(RAIL_G - 8, y_g0 - 7, "GND", 11, COL["gnd"], "end", "700")
        o += text(RAIL_G - 8, y_v0 - 7, "3V3", 11, COL["pwr"], "end", "700")
    else:
        # 38-pin: 3V3 is the first left-hand pin: over the top of the board and down the right-hand rail.
        # GND from the right-hand GND under the OLED.
        y_v0, y_g0 = find(left, silk="3V3")[0], find(right, silk="GND")[1]
        top_run = 158
        y_gf, y_vf = sn_top - 50, sn_top - 30
        s.wire([(PL, y_v0), (BX - 20, y_v0), (BX - 20, top_run), (RAIL_V, top_run), (RAIL_V, y_vf), (X_P, y_vf),
                (X_P, y_vf + 10)], "pwr", 4)
        s.wire([(o_r, y_ov), (RAIL_V, y_ov)], "pwr")
        s.dot(RAIL_V, y_ov, "pwr")
        s.wire([(X_V, y_vf), (X_V, y_v), (XM, y_v)], "pwr")
        s.dot(X_V, y_vf, "pwr")
        s.wire([(o_r, y_og), (RAIL_G, y_og), (RAIL_G, y_gf), (X_G, y_gf), (X_G, y_g), (XM, y_g)], "gnd", 4)
        s.wire([(PR, y_g0), (RAIL_G, y_g0)], "gnd", 4)
        s.dot(RAIL_G, y_g0, "gnd")
        s.wire([(BMS_GX, b_bot), (BMS_GX, y_gf)], "gnd")
        s.dot(BMS_GX, y_gf, "gnd")
        pu_top = y_vf
        o += text(BX - 12, top_run - 8, "3V3 rail, from the ESP32's 3V3 pin", 11, COL["pwr"], weight="700")
        o += text(RAIL_G - 8, y_g0 - 7, "GND rail", 11, COL["gnd"], "end", "700")

    # 10k pull-up: 3.3V down through the resistor to CAN TX
    r0, r1 = pu_top + 10, pu_top + 46
    if not p38:                                  # (38-pin: the 3V3 feed already ends on the resistor)
        s.wire([(X_P, pu_top), (X_P, r0)], "pwr", 2)
        s.dot(X_P, pu_top, "pwr")
    s.wire([(X_P, r1), (X_P, y_pu), (X_T, y_pu)], "can", 2)
    s.dot(X_T, y_pu, "can")
    o += resistor_v(X_P, r0, r1)
    o += text(X_P + 13, r0 + 16, "10k", 12, weight="700")
    o += text(X_P + 13, r0 + 30, "pull-up", 11, MUTE)

    # ---- parts
    py0 = 110
    parts = [f"ESP32 {'DevKit V1, 30-pin' if not p38 else 'DevKitC-style, 38-pin'}: ESP32-WROOM-32 / 32E / 32D",
             "SN65HVD230 CAN board, 3.3V (120 Ω fitted, marked 121)",
             "10k resistor: CAN TX pull-up",
             "2 × 3.5k resistors: BMS link",
             "1.3\" SH1106 I2C OLED, 4-pin (optional)",
             "Keypad: 5-way + SET + RST, 8-pin, no VCC pin (optional)",
             "Network cable (RJ45 breakout, or cut a patch lead)",
             "2- or 3-core cable to the ANT BMS",
             "5V USB phone charger and a USB cable"]
    ph = 46 + sum(len(wrap(t, 62)) * 16 + 3 for t in parts) - 4
    o += f'<rect x="20" y="{py0}" width="450" height="{ph}" rx="8" fill="#f6f7f9" stroke="#d0d4da"/>\n'
    o += text(34, py0 + 24, "Parts", 14, weight="700")
    yy = py0 + 46
    for t in parts:
        for k, ln in enumerate(wrap(t, 62)):
            o += text(34, yy, ("•  " if k == 0 else "    ") + ln, 12, "#333")
            yy += 16
        yy += 3
    assert yy < py0 + ph + 6, f"parts overflow in {path}: {yy} > {py0 + ph}"

    # ---- notes, full width at the bottom
    v_in = "VIN" if not p38 else "5V"
    col1 = [
        "Power: the ESP32's USB socket from a 5V phone charger, which floats (no earth): the SMILE5's BMS "
        "socket has no ground pin.  Nothing else needs 5V.",
        f"¹ Or 5V into the {v_in} pin instead of USB - never both.  The 3V3 pin feeds the SN65HVD230, the OLED "
        "and the 10k pull-up.",
        "A dot joins wires; a hop crosses without joining.  Pins are named as printed on each module; their "
        "order on yours may differ.",
        "Keypad keys are plain switches to COM, no resistors.  Never wire its RST to the ESP32's EN pin; nothing "
        "with a pull-up on GPIO12 (SET) or GPIO15 (RST).",
        "ANT BMS: a 3.5k resistor in series in both lines.  GPIO17 → BMS RX only when the BMS has no display "
        "fitted; with the display leave it off."]
    col2 = [
        "SN65HVD230: 3.3V only.  Its 120 Ω resistor (marked 121) stays fitted: AntBmsToCan is one end of the bus.",
        "10k pull-up from CAN TX (GPIO4) to 3V3: keeps the bus free while the ESP32 starts.",
        "SMILE5: the battery cable goes into the socket labelled BMS, not CAN/RS485.  SOFAR ME3000SP: "
        "CAN H / CAN L per its manual.  More: can-sn65hvd230.svg, can-bus.svg.",
        "The ESP32 must be a classic ESP32-WROOM-32 / 32E / 32D board: not S2, S3 or C3, and not WROVER "
        "(it uses GPIO16/17 for its memory).",
        f"MCP2515 build (the original, still supported; the firmware finds whichever is fitted): GPIO18, 19, "
        f"23, 5 - see {MCP_REF}."]
    ny = chg_top + 72
    nb, nh = notes_cols(20, ny, W_WIRING - 40, "Notes", [col1, col2], 98)
    o += nb
    h = ny + nh + 20

    s.check(path)
    head = text(20, 34, f"Wiring: {title}", 20, weight="700")
    head += text(20, 58, "The v3 build (SN65HVD230).  Every wire, for building from scratch.  Seen from above, "
                         "USB at the bottom.  Module pins are named as printed on each module.", 13, MUTE)
    head += legend(88)
    (OUT / path).write_text(svg(W_WIRING, h, head + board_bg + s.render() + pins + o,
                                f"Complete wiring of AntBmsToCan on the {title} board"))


board(TITLE_30, DEVKIT_30_LEFT, DEVKIT_30_RIGHT, "pinout-30pin.svg")
board(TITLE_38, DEVKIT_38_LEFT, DEVKIT_38_RIGHT, "pinout-38pin.svg")
wiring(TITLE_30, DEVKIT_30_LEFT, DEVKIT_30_RIGHT, "wiring-30pin.svg")
wiring(TITLE_38, DEVKIT_38_LEFT, DEVKIT_38_RIGHT, "wiring-38pin.svg")
print("Wrote pinout-30pin.svg, pinout-38pin.svg, wiring-30pin.svg, wiring-38pin.svg")
