#!/usr/bin/env python3
"""
make_pinouts.py - draws the wiring diagrams in this folder from the pin lists below.

    python3 docs/make_pinouts.py

Writes pinout-30pin.svg, pinout-38pin.svg, power.svg, wiring-30pin.svg and wiring-38pin.svg next to
this script.  If you change include/pins.h, change the lists here to match and run it again.
Plain SVG on a white background, so it reads the same in GitHub's light and dark themes.

Built from AlphaRTU2TCP's docs/make_pinouts.py: the same drawing pieces (the board, module boxes,
and a wire sheet that hops one wire over another where they cross and dots every joint), with the
Sofar box's own modules - no W5500 and no DB9 power; an RS485 module to the ME3000SP's "485s"
terminal, a relay module, and 5V power.
"""
from pathlib import Path

OUT = Path(__file__).resolve().parent
FONT = "Helvetica, Arial, sans-serif"
COL = {"relay": "#6a3fb5", "rs": "#d14900", "oled": "#b0127a", "nav": "#00806a",
       "v5": "#b26b00", "pwr": "#e4002b", "gnd": "#111111", "no": "#8a8a8a"}
MUTE = "#6b6b6b"
BOARD = "#1d3557"
SHIELD = "#c9ccd1"

# Each pin: (board label, GPIO number or "", colour key, where it goes, note)
# Top to bottom, as seen from above with the USB socket at the bottom.  Matches include/pins.h.
DEVKIT_30_LEFT = [
    ("EN", "", "no", "Don't connect", "reset button"),
    ("VP", "36", "no", "Spare", "input only"),
    ("VN", "39", "no", "Spare", "input only"),
    ("D34", "34", "no", "Spare", "input only"),
    ("D35", "35", "no", "Spare", "input only"),
    ("D32", "32", "nav", "Nav UP", ""),
    ("D33", "33", "rs", "RS485 DE+RE", "only on MAX485 boards"),
    ("D25", "25", "nav", "Nav DWN", ""),
    ("D26", "26", "nav", "Nav LFT", ""),
    ("D27", "27", "nav", "Nav RHT", ""),
    ("D14", "14", "nav", "Nav MID", ""),
    ("D12", "12", "nav", "Nav SET", "switch to COM only"),
    ("D13", "13", "no", "Spare", ""),
    ("GND", "", "gnd", "Ground", "5V supply -, nav COM"),
    ("VIN", "", "v5", "5V in", "5V supply + (or USB); relay VCC if fitted"),
]
DEVKIT_30_RIGHT = [
    ("D23", "23", "no", "Spare", ""),
    ("D22", "22", "oled", "OLED SCL", ""),
    ("TX0", "1", "no", "USB serial", "leave"),
    ("RX0", "3", "no", "USB serial", "leave"),
    ("D21", "21", "oled", "OLED SDA", ""),
    ("D19", "19", "no", "Spare", ""),
    ("D18", "18", "no", "Spare", ""),
    ("D5", "5", "no", "Spare", ""),
    ("TX2", "17", "rs", "RS485 DI / RXD", ""),
    ("RX2", "16", "rs", "RS485 RO / TXD", ""),
    ("D4", "4", "relay", "Relay IN", "if a relay is fitted"),
    ("D2", "2", "no", "On-board LED", "leave"),
    ("D15", "15", "nav", "Nav RST (Back)", "switch to COM only"),
    ("GND", "", "gnd", "Ground", "modules, relay"),
    ("3V3", "", "pwr", "3.3V out", "feeds the modules (+ optional caps)"),
]

DEVKIT_38_LEFT = [
    ("3V3", "", "pwr", "3.3V out", "feeds the modules (+ optional caps)"),
    ("EN", "", "no", "Don't connect", "reset button"),
    ("VP", "36", "no", "Spare", "input only"),
    ("VN", "39", "no", "Spare", "input only"),
    ("34", "34", "no", "Spare", "input only"),
    ("35", "35", "no", "Spare", "input only"),
    ("32", "32", "nav", "Nav UP", ""),
    ("33", "33", "rs", "RS485 DE+RE", "only on MAX485 boards"),
    ("25", "25", "nav", "Nav DWN", ""),
    ("26", "26", "nav", "Nav LFT", ""),
    ("27", "27", "nav", "Nav RHT", ""),
    ("14", "14", "nav", "Nav MID", ""),
    ("12", "12", "nav", "Nav SET", "switch to COM only"),
    ("GND", "", "gnd", "Ground", "5V supply -, nav COM"),
    ("13", "13", "no", "Spare", ""),
    ("SD2", "9", "no", "Flash chip", "never use"),
    ("SD3", "10", "no", "Flash chip", "never use"),
    ("CMD", "11", "no", "Flash chip", "never use"),
    ("5V", "", "v5", "5V in", "5V supply + (or USB); relay VCC if fitted"),
]
DEVKIT_38_RIGHT = [
    ("GND", "", "gnd", "Ground", "modules, relay"),
    ("23", "23", "no", "Spare", ""),
    ("22", "22", "oled", "OLED SCL", ""),
    ("TX", "1", "no", "USB serial", "leave"),
    ("RX", "3", "no", "USB serial", "leave"),
    ("21", "21", "oled", "OLED SDA", ""),
    ("GND", "", "gnd", "Ground", ""),
    ("19", "19", "no", "Spare", ""),
    ("18", "18", "no", "Spare", ""),
    ("5", "5", "no", "Spare", ""),
    ("17", "17", "rs", "RS485 DI / RXD", ""),
    ("16", "16", "rs", "RS485 RO / TXD", ""),
    ("4", "4", "relay", "Relay IN", "if a relay is fitted"),
    ("0", "0", "no", "BOOT button", "leave"),
    ("2", "2", "no", "Status LED", "leave (LED if fitted)"),
    ("15", "15", "nav", "Nav RST (Back)", "switch to COM only"),
    ("SD1", "8", "no", "Flash chip", "never use"),
    ("SD0", "7", "no", "Flash chip", "never use"),
    ("CLK", "6", "no", "Flash chip", "never use"),
]


def esc(t):
    return t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def svg(w, h, body, label):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}" '
            f'role="img" aria-label="{esc(label)}" font-family="{FONT}">\n'
            f'<rect width="{w}" height="{h}" fill="#ffffff"/>\n{body}</svg>\n')


def text(x, y, t, size=14, fill="#111111", anchor="start", weight="400"):
    return (f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" '
            f'font-weight="{weight}">{esc(t)}</text>\n')


def wire(x1, y1, x2, y2, c):
    dash = ' stroke-dasharray="3 4"' if c == "no" else ""
    width = 1.5 if c == "no" else 3
    return f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{COL[c]}" stroke-width="{width}"{dash}/>\n'


def legend(y):
    items = [("rs", "RS485 module"), ("oled", "OLED"), ("nav", "Navigation buttons"), ("relay", "Relay module"),
             ("v5", "5V power"), ("pwr", "3.3V power"), ("gnd", "Ground"), ("no", "Leave empty")]
    out, x = "", 20
    for c, name in items:
        out += f'<circle cx="{x + 6}" cy="{y - 5}" r="6" fill="{COL[c]}"/>\n' + text(x + 18, y, name, 13)
        x += 30 + len(name) * 7.2
    return out


def board(title, left, right, path):
    n = max(len(left), len(right))
    y0, dy, bx, bw = 210, 34, 430, 240
    last = y0 + (n - 1) * dy
    btm = last + 60
    h = btm + 30
    b = text(20, 34, title, 20, weight="700")
    b += text(20, 58, "Seen from above: components up, aerial at the top, USB at the bottom.", 13, MUTE)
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
            b += wire(px, y, wx, y, c)
            fill = "#ffffff" if c == "no" else COL[c]
            ring = COL[c] if c != "gnd" else "#ffffff"
            b += f'<circle cx="{px}" cy="{y}" r="7" fill="{fill}" stroke="{ring}" stroke-width="2"/>\n'
            b += f'<circle cx="{px}" cy="{y}" r="2.5" fill="{BOARD}"/>\n'
            b += text(px + 14 if L else px - 14, y + 4, silk, 12, "#ffffff", "start" if L else "end", "700")
            if gp:
                b += text(wx + 6 if L else wx - 6, y - 6, f"GPIO{gp}", 10, MUTE, "start" if L else "end")
            dev_t = f'<tspan fill="{COL[c]}" font-weight="700">{esc(dev)}</tspan>'
            note_t = f'<tspan fill="{MUTE}" font-size="12">{esc(note)}</tspan>' if note else ""
            parts = f"{note_t}  {dev_t}" if L and note else (f"{dev_t}  {note_t}" if note else dev_t)
            b += (f'<text x="{350 if L else 750}" y="{y + 5}" font-size="14" '
                  f'text-anchor="{"end" if L else "start"}">{parts}</text>\n')
    (OUT / path).write_text(svg(1100, h, b, title + " with each pin labelled with where it connects"))


# ------------------------------------------------------------------ shared drawing pieces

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


class Sheet:
    """Wires are right-angled polylines.  Where a horizontal run crosses another wire's vertical run
    without joining it, the horizontal one hops over it, so a crossing can't be mistaken for a joint.
    A joint is always marked with a dot."""

    def __init__(self):
        self.wires, self.dots, self.under, self.over = [], [], "", ""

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
        return self.under + out + self.over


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


def cap(x, ytop, ybot, plus_bottom=True, kind="e", ctop="gnd", cbot="pwr"):
    """A capacitor standing between two horizontal wires.  kind 'e' = electrolytic: the flat plate is +,
    the curved plate (the stripe on the can) is -.  kind 'c' = ceramic, no polarity."""
    m = (ytop + ybot) / 2
    out = (f'<line x1="{x}" y1="{ytop}" x2="{x}" y2="{m - 4}" stroke="{COL[ctop]}" stroke-width="2"/>'
           f'<line x1="{x}" y1="{m + 4}" x2="{x}" y2="{ybot}" stroke="{COL[cbot]}" stroke-width="2"/>\n')
    flat_top = f'<line x1="{x - 11}" y1="{m - 4}" x2="{x + 11}" y2="{m - 4}" stroke="#111" stroke-width="2.5"/>'
    flat_bot = f'<line x1="{x - 11}" y1="{m + 4}" x2="{x + 11}" y2="{m + 4}" stroke="#111" stroke-width="2.5"/>'
    if kind == "c":
        return out + flat_top + flat_bot + "\n"
    if plus_bottom:
        curved = f'<path d="M{x - 11} {m - 8} Q{x} {m - 1} {x + 11} {m - 8}" fill="none" stroke="#111" stroke-width="2.5"/>'
        return out + curved + flat_bot + text(x - 13, m + 15, "+", 12, COL["pwr"], "end", "700") + "\n"
    curved = f'<path d="M{x - 11} {m + 8} Q{x} {m + 1} {x + 11} {m + 8}" fill="none" stroke="#111" stroke-width="2.5"/>'
    return out + flat_top + curved + text(x - 13, m - 7, "+", 12, COL["pwr"], "end", "700") + "\n"


def box(x, y, w, h, t, sub):
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="6" fill="none" stroke="#111" stroke-width="2"/>\n'
            + text(x + w / 2, y - 10, t, 14, anchor="middle", weight="700")
            + (text(x + w / 2, y + h + 22, sub, 12, MUTE, "middle") if sub else ""))


def in_board_note(silk, gp, c):
    if c != "no":
        if gp in ("12", "15"):
            return f"GPIO{gp}, switch only"
        return f"GPIO{gp}" if gp else ""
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
    if gp in ("6", "7", "8", "9", "10", "11"):
        return "flash: never"
    if gp in ("13", "5", "18", "19", "23"):
        return f"GPIO{gp} spare"
    return ""


def esp_board(left, right, y0):
    n = max(len(left), len(right))
    top, btm = y0 - 110, y0 + (n - 1) * DY + 60
    cx = BX + BW / 2
    b = f'<rect x="{BX}" y="{top}" width="{BW}" height="{btm - top}" rx="10" fill="{BOARD}"/>\n'
    b += f'<rect x="{cx - 80}" y="{top + 12}" width="160" height="62" rx="4" fill="{SHIELD}"/>\n'
    b += (f'<path d="M{cx - 54} {top + 22}h18v18h18v-18h18v18h18v-18h18v18h18v-18h4" fill="none" '
          f'stroke="#3a3f47" stroke-width="3"/>\n')
    b += text(cx, top + 66, "ESP-WROOM-32", 12, "#2a2e35", "middle", "700")
    b += f'<rect x="{cx - 35}" y="{btm - 26}" width="70" height="44" rx="4" fill="{SHIELD}"/>\n'
    b += text(cx, btm + 2, "USB", 12, "#2a2e35", "middle", "700")
    bg, b = b, ""
    for L, pins in ((True, left), (False, right)):
        for i, (silk, gp, c, _dev, _note) in enumerate(pins):
            y = y0 + i * DY
            px = PL if L else PR
            fill = "#ffffff" if c == "no" else COL[c]
            ring = COL[c] if c != "gnd" else "#ffffff"
            b += f'<circle cx="{px}" cy="{y}" r="7" fill="{fill}" stroke="{ring}" stroke-width="2"/>\n'
            b += f'<circle cx="{px}" cy="{y}" r="2.5" fill="{BOARD}"/>\n'
            b += text(px + 14 if L else px - 14, y + 4, silk, 12, "#ffffff", "start" if L else "end", "700")
            note = in_board_note(silk, gp, c)
            if note:
                b += text(px + 48 if L else px - 48, y + 4, note, 11,
                          "#8f9bb0" if c == "no" else "#c8d2e0", "start" if L else "end")
    return bg, b, top, btm


def find(pins, y0, gp=None, silk=None):
    hits = [y0 + i * DY for i, p in enumerate(pins) if (gp is not None and p[1] == gp) or (silk and p[0] == silk)]
    assert hits, (gp, silk)
    return hits




# ------------------------------------------------------------------ power.svg

def power():
    b = text(20, 34, "Power: 5V into the ESP32 board", 20, weight="700")
    b += text(20, 52, "The board's own regulator makes 3.3V for the ESP32, RS485 module and OLED.  "
                      "A relay module, if fitted, runs on the 5V.  Use one 5V source at a time.  Dashed = optional.", 13, MUTE)
    # --- the normal way: a 5V supply to the VIN / 5V pin
    b += box(20, 110, 200, 110, "5V supply, at least 1A", "a plug-in 5V PSU, or a buck set to 5V")
    b += text(40, 150, "+5V", 13) + text(40, 198, "GND", 13)
    b += box(430, 110, 250, 180, "ESP32 board", "")
    b += text(450, 150, "VIN (30-pin) / 5V (38-pin)", 13) + text(450, 198, "GND", 13)
    b += text(662, 230, "3V3 pin", 13, anchor="end") + text(662, 270, "GND", 13, anchor="end")
    b += text(470, 250, "its regulator → 3V3", 11, MUTE)
    b += wire(220, 146, 430, 146, "v5") + wire(220, 194, 430, 194, "gnd")
    # 3V3 out to the modules, with the capacitors
    b += wire(680, 226, 1060, 226, "pwr") + text(940, 218, "3.3V to the RS485 module and OLED", 12, COL["pwr"], "middle", "700")
    b += wire(680, 266, 1060, 266, "gnd") + text(900, 286, "GND to every module", 12, MUTE, "middle")
    for cx, kind in ((740, "e"), (780, "c")):
        b += cap(cx, 226, 266, plus_bottom=False, kind=kind, ctop="pwr", cbot="gnd")
        b += f'<circle cx="{cx}" cy="226" r="4" fill="{COL["pwr"]}"/><circle cx="{cx}" cy="266" r="4" fill="{COL["gnd"]}"/>\n'
    b += f'<rect x="704" y="208" width="100" height="76" rx="6" fill="none" stroke="#888" stroke-width="1.5" stroke-dasharray="6 4"/>\n'
    b += text(760, 304, "Optional: 1000µF 10V + 100nF", 11, MUTE, "middle", "700")
    b += text(760, 320, "only if the board resets as WiFi starts", 11, MUTE, "middle")
    # 5V on to the relay, above everything
    for x1, y1, x2, y2 in ((325, 146, 325, 78), (325, 78, 1060, 78)):
        b += f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{COL["v5"]}" stroke-width="3" stroke-dasharray="8 5"/>\n'
    b += f'<circle cx="325" cy="146" r="5" fill="{COL["v5"]}"/>\n'
    b += text(900, 70, "Optional: 5V to a relay module's VCC, only if a relay is fitted", 12, COL["v5"], "middle", "700")

    # --- alternatives
    y1 = 370
    b += f'<line x1="20" y1="{y1 - 20}" x2="1080" y2="{y1 - 20}" stroke="#d0d4da" stroke-width="1"/>\n'
    b += text(20, y1 + 14, "Alternatives", 17, weight="700")
    b += box(20, y1 + 60, 220, 50, "USB charger, at least 1A", "")
    b += box(480, y1 + 50, 230, 120, "ESP32 board", "")
    b += f'<rect x="480" y="{y1 + 70}" width="44" height="30" rx="3" fill="{SHIELD}"/>\n'
    b += text(502, y1 + 89, "USB", 11, "#2a2e35", "middle", "700")
    b += f'<path d="M240 {y1 + 85}H480" stroke="#555" stroke-width="5" fill="none"/>\n'
    b += text(360, y1 + 76, "USB cable", 12, MUTE, "middle")
    b += text(540, y1 + 125, "VIN / 5V pin then gives", 12, MUTE) + text(540, y1 + 141, "about 4.7V for the relay", 12, MUTE)
    notes = ["USB: as the old Sofar2mqtt (5V micro-USB).  Fine on its own - the lightest build is the ESP32 "
             "and the RS485 module on a USB charger.  Don't also feed the VIN / 5V pin.",
             "From a higher DC supply (e.g. 12V): a buck converter set to 5.0V into the VIN / 5V pin, as the "
             "5V supply above.  Set the buck before connecting it.",
             "Never feed the 3V3 pin and the VIN / 5V pin (or USB) at the same time.",
             "Draw: about 0.3-0.4W for the ESP32, OLED and RS485 module; a 5V relay coil adds about 0.4W "
             "while energised."]
    yy = y1 + 210
    for t in notes:
        for k, ln in enumerate(wrap(t, 120)):
            b += text(20, yy, ("•  " if k == 0 else "    ") + ln, 13, "#333")
            yy += 18
        yy += 6
    (OUT / "power.svg").write_text(svg(1100, yy + 10, b, "Power: a 5V supply into the ESP32's VIN or 5V pin; its "
                                       "regulator's 3.3V feeds the modules; the 5V also feeds the relay; or USB"))


# ------------------------------------------------------------------ wiring-30pin.svg / wiring-38pin.svg

DY = 44                          # pin pitch on the drawing
BX, BW = 520, 320                # ESP32 board
PL, PR = BX + 16, BX + BW - 16   # left / right pin centres
XM, WM = 910, 210                # right-hand module column (OLED, RS485, relay)
NAV_RISE = 850                   # where the navigation RST wire comes up to GPIO15
RAIL_V, RAIL_G = 1440, 1465      # the 3V3 / GND rails down the right-hand side
NAV_X, NAV_W = 150, 180
X_5V, X_SG = 470, 440            # where the 5V supply's + and - wires rise to the board


def wiring(title, left, right, path):
    top_power = left[0][0] == "3V3"          # 38-pin: 3V3 is the first left pin; 30-pin: last right pin
    y0 = 420 if top_power else 300
    L = lambda gp: find(left, y0, gp)[0]
    R = lambda gp: find(right, y0, gp)[0]
    s = Sheet()
    o = ""                                     # things drawn over the wires

    # Pins from include/pins.h
    r_scl, r_sda, r_tx2, r_rx2, r_in, r_bk = R("22"), R("21"), R("17"), R("16"), R("4"), R("15")
    l_up, l_dwn, l_lft, l_rht, l_mid, l_set = L("32"), L("25"), L("26"), L("27"), L("14"), L("12")
    l_13, l_33 = L("13"), L("33")
    l_gnd = find(left, y0, silk="GND")[0]
    l_5v = find(left, y0, silk="5V" if top_power else "VIN")[0]
    v5_name = "5V" if top_power else "VIN"
    xr = XM + WM

    board, pins, btop, bbtm = esp_board(left, right, y0)

    # ---- OLED, straight across from GPIO22 / GPIO21
    o_top, o_bot = r_scl - 54, r_sda + 26
    o += mbox(XM, o_top, WM, o_bot - o_top, "oled")
    s.wire([(PR, r_scl), (XM, r_scl)], "oled")
    s.wire([(PR, r_sda), (XM, r_sda)], "oled")
    o += mpin(XM, r_scl, "SCL", "L", "oled") + mpin(XM, r_sda, "SDA", "L", "oled")
    y_ov, y_og = r_scl + DY, r_scl + 2 * DY
    o += mpin(xr, y_ov, "VCC", "R", "pwr") + mpin(xr, y_og, "GND", "R", "gnd")
    o += text(XM + 12, o_top + 22, "OLED", 15, COL["oled"], weight="700")
    o += text(XM + 60, o_top + 22, "1.3\" SH1106, I2C", 11, MUTE)

    # ---- RS485, straight across from GPIO17 / GPIO16, out to the inverter's 485s terminal
    rs_top, rs_bot = r_tx2 - 50, r_rx2 + 16
    o += mbox(XM, rs_top, WM, rs_bot - rs_top, "rs")
    s.wire([(PR, r_tx2), (XM, r_tx2)], "rs")
    s.wire([(PR, r_rx2), (XM, r_rx2)], "rs")
    o += mpin(XM, r_tx2, "RXD", "L", "rs") + mpin(XM, r_rx2, "TXD", "L", "rs")
    o += mpin(xr, r_tx2, "A+", "R", "rs") + mpin(xr, r_rx2, "B-", "R", "rs")
    o += text(XM + 12, rs_top + 20, "RS485", 15, COL["rs"], weight="700")
    o += text(XM + 12, rs_top + 35, "3.3V, auto-direction", 11, MUTE)
    x_rsg, x_rsv = XM + 150, XM + 186          # its GND / VCC on the top edge
    o += mpin(x_rsg, rs_top, "GND", "T", "gnd", 11) + mpin(x_rsv, rs_top, "VCC", "T", "pwr", 11)
    t_x = xr + 50
    o += mbox(t_x, rs_top + 18, 150, rs_bot - rs_top - 18, "rs")
    s.wire([(xr, r_tx2), (t_x, r_tx2)], "rs")
    s.wire([(xr, r_rx2), (t_x, r_rx2)], "rs")
    o += mpin(t_x, r_tx2, "A", "L", "rs") + mpin(t_x, r_rx2, "B", "L", "rs")
    o += text(t_x + 120, r_tx2 + 26, "485s", 13, COL["rs"], "middle", "700")
    o += lines(t_x, rs_top - 100, ["The inverter's two-wire", "RS485 terminal, marked 485s:", "a twisted pair; if nothing",
                                   "answers, swap A and B"], 12, "#333", gap=15)

    # ---- relay module, straight across from GPIO4 (only on a box with a relay)
    rl_top, rl_bot = r_in - 22, r_in + 108
    o += mbox(XM, rl_top, WM, rl_bot - rl_top, "relay", dash=True)
    s.wire([(PR, r_in), (XM, r_in)], "relay")
    o += mpin(XM, r_in, "IN", "L", "relay")
    o += lines(XM + 12, r_in + 30, ["Relay module", ""], 15, COL["relay"], weight="700")
    o += lines(XM + 12, r_in + 48, ["1-channel, 5V coil,", "high-level trigger;", "only if a relay is fitted"], 11, MUTE, gap=14)
    x_rlg, x_rlv = XM + 150, XM + 186          # its GND / VCC on the bottom edge
    o += mpin(x_rlg, rl_bot, "GND", "B", "gnd", 11) + mpin(x_rlv, rl_bot, "VCC", "B", "v5", 11)
    for k, nm in enumerate(("COM", "NO", "NC")):
        yk = r_in + k * 26
        o += mpin(xr, yk, nm, "R", "relay", 11)
        o += f'<line x1="{xr}" y1="{yk}" x2="{xr + 36}" y2="{yk}" stroke="{COL["relay"]}" stroke-width="2" stroke-dasharray="5 4"/>\n'
    o += lines(xr + 44, r_in + 4, ["to the CT and changeover", "wiring, as on the old box", "(not drawn)"], 11, "#333", gap=14)

    # ---- navigation module on the left
    l_rst = l_13                               # its RST sits beside the spare GPIO13
    n_top, n_bot = l_up - 30, max(l_gnd, l_rst) + 26
    o += mbox(NAV_X, n_top, NAV_W, n_bot - n_top, "nav")
    o += lines(NAV_X + 12, n_top + 24, ["Navigation", "module, 8-pin"], 13, COL["nav"], weight="700", gap=16)
    o += lines(NAV_X + 12, n_top + 84, ["5-way joystick", "+ SET and RST", "", "plain switches", "to COM:", "no resistors,", "no VCC pin"], 11, MUTE, gap=14)
    nx = NAV_X + NAV_W
    for y, nm in ((l_up, "UP"), (l_dwn, "DWN"), (l_lft, "LFT"), (l_rht, "RHT"), (l_mid, "MID"), (l_set, "SET")):
        s.wire([(nx, y), (PL, y)], "nav")
        o += mpin(nx, y, nm, "R", "nav")
    s.wire([(nx, l_gnd), (PL, l_gnd)], "gnd")
    o += mpin(nx, l_gnd, "COM", "R", "gnd")
    o += mpin(nx, l_rst, "RST", "R", "nav")
    # DE/RE, only for MAX485-style boards
    s.wire([(PL, l_33), (PL - 50, l_33)], "rs", 2, dash=True)
    o += text(PL - 56, l_33 + 4, "DE+RE, MAX485 only", 11, COL["rs"], "end")

    # ---- the 5V supply, below the navigation module, into VIN / 5V and the GND by COM
    sp_top = max(n_bot, l_5v) + 40
    sp_v, sp_g = sp_top + 26, sp_top + 62
    o += mbox(NAV_X, sp_top, NAV_W, 84, "v5")
    o += lines(NAV_X + 12, sp_top + 24, ["5V supply", "at least 1A"], 13, COL["v5"], weight="700", gap=16)
    o += mpin(nx, sp_v, "+5V", "R", "v5", 11) + mpin(nx, sp_g, "GND", "R", "gnd", 11)
    o += lines(NAV_X, sp_top + 104, ["or a USB charger in the", "ESP32's USB socket instead", "(see power.svg)"], 11, MUTE, gap=14)
    s.wire([(nx, sp_v), (X_5V, sp_v), (X_5V, l_5v), (PL, l_5v)], "v5", 4)
    s.wire([(nx, sp_g), (X_SG, sp_g), (X_SG, l_gnd)], "gnd", 4)
    s.dot(X_SG, l_gnd, "gnd")
    o += text(PL - 20, l_5v - 8, f"5V → {v5_name}", 11, COL["v5"], "end", "700")

    # ---- 5V on to the relay, and the navigation RST to GPIO15, both under the board
    y5, yrst = bbtm + 40, bbtm + 70
    s.wire([(X_5V, sp_v), (X_5V, y5), (x_rlv, y5), (x_rlv, rl_bot)], "v5", 3, dash=True)
    s.dot(X_5V, sp_v, "v5")
    s.wire([(nx, l_rst), (nx + 40, l_rst), (nx + 40, yrst), (NAV_RISE, yrst), (NAV_RISE, r_bk), (PR, r_bk)], "nav")
    o += text(BX + 40, y5 - 6, f"Optional: 5V from {v5_name} → relay VCC (only with a relay)", 11, COL["v5"], weight="700")
    o += text(BX + 40, yrst - 6, "navigation RST → GPIO15 (Back)", 11, COL["nav"], weight="700")

    # ---- 3V3 and GND rails down the right-hand side, to the OLED, RS485 and relay
    if not top_power:
        # 30-pin: GND and 3V3 are the last two right-hand pins
        y_g = find(right, y0, silk="GND")[-1]
        y_v = find(right, y0, silk="3V3")[0]
        s.wire([(PR, y_g), (RAIL_G, y_g), (RAIL_G, y_og), (xr, y_og)], "gnd", 4)
        s.wire([(PR, y_v), (RAIL_V, y_v), (RAIL_V, y_ov), (xr, y_ov)], "pwr", 4)
        s.wire([(x_rlg, rl_bot), (x_rlg, y_g)], "gnd")
        s.dot(x_rlg, y_g, "gnd")
        for cx, kind in ((878, "e"), (908, "c")):
            o += cap(cx, y_g, y_v, kind=kind)
            s.dot(cx, y_g, "gnd")
            s.dot(cx, y_v, "pwr")
        o += f'<rect x="858" y="{y_g - 10}" width="70" height="{y_v - y_g + 20}" rx="6" fill="none" stroke="#888" stroke-width="1.5" stroke-dasharray="6 4"/>\n'
        o += lines(PR + 40, y_v + 24, ["Optional: 1000µF 10V + 100nF,", "only if the board resets as WiFi", "starts (stripe / - to GND)"], 11, MUTE, gap=14)
        o += text(RAIL_V - 14, y_v - 7, "3V3 rail", 11, COL["pwr"], "end", "700")
        o += text(RAIL_V - 14, y_g - 7, "GND rail", 11, COL["gnd"], "end", "700")
        notes_box = (20, 110, 450, n_top - 132)
    else:
        # 38-pin: 3V3 is the first left-hand pin, GND the first right-hand one; rails across the top
        y_v, y_g = find(left, y0, silk="3V3")[0], find(right, y0, silk="GND")[0]
        yg, yv = 220, 280
        s.wire([(PL, y_v), (500, y_v), (500, yv), (RAIL_V, yv), (RAIL_V, y_ov), (xr, y_ov)], "pwr", 4)
        s.wire([(PR, y_g), (NAV_RISE, y_g), (NAV_RISE, yg), (RAIL_G, yg), (RAIL_G, rl_bot + 22),
                (x_rlg, rl_bot + 22), (x_rlg, rl_bot)], "gnd", 4)
        s.wire([(xr, y_og), (RAIL_G, y_og)], "gnd")
        s.dot(RAIL_G, y_og, "gnd")
        for cx, kind in ((610, "e"), (640, "c")):
            o += cap(cx, yg, yv, kind=kind)
            s.dot(cx, yg, "gnd")
            s.dot(cx, yv, "pwr")
        o += f'<rect x="590" y="{yg - 10}" width="70" height="{yv - yg + 20}" rx="6" fill="none" stroke="#888" stroke-width="1.5" stroke-dasharray="6 4"/>\n'
        o += lines(668, yg - 66, ["Optional: 1000µF 10V + 100nF,", "only if the board resets as", "WiFi starts (stripe / - to GND)"], 11, MUTE, gap=14)
        o += text(1110, yg - 8, "GND rail, from the ESP32's GND pin", 11, COL["gnd"], weight="700")
        o += text(1110, yv - 8, "3V3 rail, from the ESP32's 3V3 pin", 11, COL["pwr"], weight="700")
        notes_box = (20, yv + 30, 450, n_top - yv - 50)
        y_v = None
    # RS485 power: taps off the rails above the module
    s.wire([(x_rsv, rs_top), (x_rsv, rs_top - 20), (RAIL_V, rs_top - 20)], "pwr")
    s.dot(RAIL_V, rs_top - 20, "pwr")
    s.wire([(x_rsg, rs_top), (x_rsg, rs_top - 40), (RAIL_G, rs_top - 40)], "gnd")
    s.dot(RAIL_G, rs_top - 40, "gnd")
    if top_power:
        # 3V3 rail continues down past the OLED to the RS485 tap
        s.wire([(RAIL_V, y_ov), (RAIL_V, rs_top - 20)], "pwr", 4)
        s.dot(RAIL_V, y_ov, "pwr")
    h = max(yrst + 40, sp_top + 104 + 3 * 14)

    # ---- notes
    nx0, ny0, nw, nh = notes_box
    o += f'<rect x="{nx0}" y="{ny0}" width="{nw}" height="{nh}" rx="8" fill="#f6f7f9" stroke="#d0d4da"/>\n'
    o += text(nx0 + 14, ny0 + 24, "Notes", 14, weight="700")
    notes = [f"Power: 5V into {v5_name} and GND, or a USB charger in the USB socket - one, not both.  Never feed 3V3.",
             "Dashed = optional.  Essential: ESP32 + RS485 module; the OLED and keys make the panel.",
             "A dot joins wires; a hop crosses without joining.",
             "Navigation keys are plain switches to COM, no resistors.  Never wire its RST to the "
             "ESP32's EN pin; nothing with a pull-up on GPIO12.",
             "RS485 module at 3.3V (MAX3485 or auto-direction).  MAX485 boards with DE/RE: DE+RE → GPIO33.",
             "Relay (dashed) only on a box that switches a CT: a 5V module with a high-level trigger "
             "(H/L jumper on H); GPIO4 high = on.  Then SofarRTU2TCP > CT relay > Fitted.",
             "GPIO5, 13, 18, 19, 23: spare (AlphaRTU2TCP's W5500 pins)."]
    yy = ny0 + 46
    for t in notes:
        for k, ln in enumerate(wrap(t, 62)):
            o += text(nx0 + 14, yy, ("•  " if k == 0 else "    ") + ln, 12, "#333")
            yy += 16
        yy += 4
    assert yy < ny0 + nh + 6, f"notes overflow in {path}: {yy} > {ny0 + nh}"

    s.check(path)
    head = text(20, 34, f"Wiring: {title}", 20, weight="700")
    head += text(20, 58, "Every wire, for building from scratch.  Seen from above, USB at the bottom.  "
                         "Module pins are named as printed on each module.", 13, MUTE)
    head += legend(88)
    (OUT / path).write_text(svg(1500, h, head + board + s.render() + pins + o,
                                f"Complete wiring of the {title} board with every module"))


# ------------------------------------------------------------------ setups.svg

def setups():
    """Four ways to build it: all in one at the inverter, a remote panel on a cable, all in one away
    from the inverter on a long RS485 run, and the lightest (no panel)."""
    PW, PH, GAP = 680, 500, 30
    out = text(20, 34, "Ways to build it", 20, weight="700")
    out += text(20, 58, "Essential: the ESP32 and the RS485 module.  The OLED and keys make the panel; the relay is "
                        "for a box that switches a CT.  Dashed = optional.", 13, MUTE)
    y_top = 84

    def enclosure(x, y, w, h, label):
        return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="10" fill="#f6f7f9" stroke="#8a8f98" '
                f'stroke-width="2"/>\n' + text(x + 10, y - 8, label, 12, "#333", weight="700"))

    def module(x, y, w, h, c, label, dash=False, sub=""):
        colour = BOARD if c == "esp" else COL[c]
        o = (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="5" fill="#ffffff" stroke="{colour}" '
             f'stroke-width="2"{' stroke-dasharray="7 5"' if dash else ""}/>\n')
        o += text(x + w / 2, y + h / 2 + (0 if sub else 5), label, 13, colour, "middle", "700")
        if sub:
            o += text(x + w / 2, y + h / 2 + 16, sub, 10, MUTE, "middle")
        return o

    def inverter(x, y):
        return (f'<rect x="{x}" y="{y}" width="120" height="150" rx="6" fill="#e9ebee" stroke="#555" stroke-width="2"/>\n'
                + text(x + 60, y + 30, "Sofar", 14, "#333", "middle", "700")
                + text(x + 60, y + 48, "inverter", 13, "#333", "middle")
                + f'<rect x="{x + 30}" y="{y + 110}" width="60" height="22" rx="3" fill="#ffffff" stroke="{COL["rs"]}" stroke-width="2"/>\n'
                + text(x + 60, y + 126, "485s", 12, COL["rs"], "middle", "700"))

    def pair(x1, y1, x2, y2, label, long=False):
        """The RS485 twisted pair: two close lines."""
        o = ""
        for d in (-3, 3):
            o += (f'<path d="M{x1} {y1 + d}H{(x1 + x2) / 2}V{y2 + d}H{x2}" fill="none" stroke="{COL["rs"]}" '
                  f'stroke-width="2.5"{' stroke-dasharray="14 4"' if long else ""}/>\n')
        return o + text((x1 + x2) / 2 + 8, min(y1, y2) - 10 if y1 != y2 else y1 - 12, label, 11, COL["rs"], "middle", "700")

    def wifi(x, y):
        o = ""
        for r in (8, 15, 22):
            o += f'<path d="M{x - r * 0.7} {y - r * 0.7} A{r} {r} 0 0 1 {x + r * 0.7} {y - r * 0.7}" fill="none" stroke="#1f6feb" stroke-width="2"/>\n'
        return o + f'<circle cx="{x}" cy="{y}" r="3" fill="#1f6feb"/>\n' + text(x + 28, y - 6, "WiFi", 11, "#1f6feb", weight="700")

    def notes(x, y, rows):
        o = ""
        for r in rows:
            for k, ln in enumerate(wrap(r, 92)):
                o += text(x, y, ("•  " if k == 0 else "    ") + ln, 12, "#333")
                y += 16
            y += 4
        return o

    def panel(i, title):
        col, row = i % 2, i // 2
        x, y = 20 + col * (PW + GAP), y_top + row * (PH + GAP)
        o = (f'<rect x="{x}" y="{y}" width="{PW}" height="{PH}" rx="12" fill="none" stroke="#d0d4da" stroke-width="1.5"/>\n'
             + text(x + 18, y + 30, title, 16, weight="700"))
        return o, x, y

    # 1. All in one, at the inverter
    o, x, y = panel(0, "1.  All in one box, at the inverter")
    o += enclosure(x + 30, y + 80, 330, 250, "One box (panel on the lid)")
    o += module(x + 50, y + 100, 130, 60, "oled", "OLED")
    o += module(x + 200, y + 100, 140, 60, "nav", "Keys", sub="5-way + SET, RST")
    o += module(x + 50, y + 180, 130, 70, "esp", "ESP32")
    o += module(x + 200, y + 180, 140, 70, "rs", "RS485")
    o += module(x + 200, y + 265, 140, 50, "relay", "Relay", dash=True)
    o += wifi(x + 115, y + 280)
    o += inverter(x + 520, y + 120)
    o += pair(x + 340, y + 215, x + 520, y + 241, "short twisted pair")
    o += notes(x + 24, y + 372, [
        "The simplest: everything in one enclosure fixed beside (or on) the inverter, the panel on its lid.",
        "Short RS485 run; the relay sits next to the CT wiring it switches.",
        "Power: a USB charger, or 5V into VIN / 5V (power.svg)."])
    out += o

    # 2. Box at the inverter, panel on a cable
    o, x, y = panel(1, "2.  Box at the inverter, panel on a cable")
    o += enclosure(x + 30, y + 80, 180, 250, "Panel plate, ~10 x 5 cm")
    o += module(x + 50, y + 100, 140, 70, "oled", "OLED")
    o += module(x + 50, y + 190, 140, 70, "nav", "Keys", sub="5-way + SET, RST")
    o += enclosure(x + 330, y + 80, 170, 250, "Box at the inverter")
    o += module(x + 345, y + 100, 140, 60, "esp", "ESP32")
    o += module(x + 345, y + 175, 140, 60, "rs", "RS485")
    o += module(x + 345, y + 250, 140, 50, "relay", "Relay", dash=True)
    o += wifi(x + 420, y + 360)
    # the panel cable: 11 conductors
    o += f'<path d="M210 0" />\n'
    for k in range(11):
        yy = y + 150 + k * 6
        c = (COL["pwr"], COL["gnd"], COL["oled"], COL["oled"])[k] if k < 4 else COL["nav"]
        o += f'<line x1="{x + 210}" y1="{yy}" x2="{x + 330}" y2="{yy}" stroke="{c}" stroke-width="2"/>\n'
    o += text(x + 270, y + 138, "~1.5 m, 11 wires", 11, "#333", "middle", "700")
    o += lines(x + 270, y + 232, ["3V3, GND,", "SDA, SCL,", "UP DWN LFT", "RHT MID SET RST"], 10, MUTE, "middle", gap=13)
    o += inverter(x + 545, y + 120)
    o += pair(x + 500, y + 205, x + 545, y + 241, "")
    o += notes(x + 24, y + 372, [
        "A small plate with the screen and keys as a nearby remote; the ESP32, RS485 and relay stay by the inverter.",
        "11 wires: 3.3V, GND, the OLED's SDA and SCL, and the seven keys (plain switches to GND).",
        "I2C is meant for short runs: 1.5 m of multicore or ribbon usually works.  Keep it away from mains "
        "cables; if the screen glitches, shorten it (or slow the OLED's clock - a one-line change).",
        "The keys don't mind the length."])
    out += o

    # 3. All in one, away from the inverter, on a long RS485 run
    o, x, y = panel(2, "3.  All in one box, away from the inverter")
    o += enclosure(x + 30, y + 80, 330, 190, "One box, e.g. indoors")
    o += module(x + 50, y + 100, 130, 60, "oled", "OLED")
    o += module(x + 200, y + 100, 140, 60, "nav", "Keys", sub="5-way + SET, RST")
    o += module(x + 50, y + 180, 130, 70, "esp", "ESP32")
    o += module(x + 200, y + 180, 140, 70, "rs", "RS485")
    o += wifi(x + 115, y + 300)
    o += inverter(x + 520, y + 120)
    o += pair(x + 340, y + 215, x + 520, y + 241, "long twisted pair", long=True)
    o += notes(x + 24, y + 372, [
        "RS485 is built for distance (tens of metres and more), so the whole box can live where you "
        "want the panel - two wires to the inverter instead of eleven.",
        "Power from a USB charger where the box is.",
        "A relay must sit by the CT wiring, so this suits a box without one."])
    out += o

    # 4. The lightest: no panel
    o, x, y = panel(3, "4.  The lightest: no panel")
    o += enclosure(x + 30, y + 80, 330, 120, "Two parts")
    o += module(x + 50, y + 105, 130, 70, "esp", "ESP32")
    o += module(x + 200, y + 105, 140, 70, "rs", "RS485")
    o += wifi(x + 115, y + 240)
    o += inverter(x + 520, y + 90)
    o += pair(x + 340, y + 140, x + 520, y + 211, "twisted pair")
    o += notes(x + 24, y + 372, [
        "Just the ESP32 and the RS485 module on a USB charger.",
        "Everything the panel does is on the web panel (http://<name>.local/ - the same screen and keys), "
        "and Home Assistant reads and controls it over Modbus TCP.",
        "It joins the WiFi built in from secrets.h; change networks from the web panel."])
    out += o

    h = y_top + 2 * PH + GAP + 20
    (OUT / "setups.svg").write_text(svg(2 * PW + GAP + 40, h, out, "Four ways to build the box: all in one at the "
                                        "inverter, a remote panel on a cable, all in one away on a long RS485 run, "
                                        "and no panel"))


board("ESP32 DevKit V1, 30-pin", DEVKIT_30_LEFT, DEVKIT_30_RIGHT, "pinout-30pin.svg")
board("ESP32 DevKitC style, 38-pin", DEVKIT_38_LEFT, DEVKIT_38_RIGHT, "pinout-38pin.svg")
power()
setups()
wiring("ESP32 DevKit V1, 30-pin", DEVKIT_30_LEFT, DEVKIT_30_RIGHT, "wiring-30pin.svg")
wiring("ESP32 DevKitC style, 38-pin", DEVKIT_38_LEFT, DEVKIT_38_RIGHT, "wiring-38pin.svg")
print("Wrote", ", ".join(p.name for p in sorted(OUT.glob("*.svg"))))
