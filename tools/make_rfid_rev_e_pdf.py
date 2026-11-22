"""Builds docs/rfid-125khz-module-rev-e.pdf, the rev E 125 kHz RFID module schematic.

The analog front-end is copied from Flipper Zero's RFID sheet (Flipper Devices, "RFID schematic",
sheet 2 of 4, 8/3/2022) and keeps Flipper's reference designators. Parts added for the
CardputerZero (power, carrier generator, data comparator, bit clock, header) are numbered from 101.

Needs Python with schemdraw 0.17 (0.18+ needs Python 3.9) and PyMuPDF:
    pip install "schemdraw==0.17" pymupdf
    python tools/make_rfid_rev_e_pdf.py
"""
from __future__ import annotations

import os
import sys

import fitz
import schemdraw
import schemdraw.elements as elm
import schemdraw.logic as logic

schemdraw.use("svg")

OUT = os.path.join(os.path.dirname(__file__), "..", "docs", "rfid-125khz-module-rev-e.pdf")
REV = "Rev E  ·  2026-11-18"
FIRMWARE = "Not supported yet (ZeroSub 0.18.18)"
SHEETS = 7

W, H = 842, 595
DARK = (0.10, 0.12, 0.16)
GREY = (0.40, 0.45, 0.50)
BLUE = (0.16, 0.47, 0.90)
LINE = (0.80, 0.82, 0.85)
FS = 8.5  # schematic text size
SCALE = 0.56  # schematic units -> points, the same on every sheet


# --------------------------------------------------------------------------- drawing helpers

def new() -> schemdraw.Drawing:
    return schemdraw.Drawing(show=False, fontsize=FS, font="Helvetica", lw=1.0, unit=2.5)


def pt(x, y):
    return (x, y)


def xy(p):
    return (p[0], p[1])


def term(d, at, text, loc="right"):
    d.add(elm.Dot(open=True, radius=0.1).at(at).label(text, loc=loc, fontsize=FS - 0.5))


def dot(d, at):
    d.add(elm.Dot(radius=0.07).at(at))


def gnd(d, at):
    d.add(elm.Ground().right().at(at))


def rail(d, at, text):
    d.add(elm.Vdd().right().at(at).label(text, fontsize=FS - 0.5))


def wire(d, *pts):
    for a, b in zip(pts, pts[1:]):
        d.add(elm.Line().endpoints(a, b))


def part(d, kind, a, b, text, loc=None, **kw):
    e = kind(**kw).endpoints(a, b)
    if loc:
        e.label(text, loc=loc)
    else:
        e.label(text)
    return d.add(e)


def ic(d, name, pins, at_pin, at, label, w=None, spacing=0.9, loc="top"):
    """pins: (name, number, side, anchor). Left/right sides list bottom-to-top in schemdraw, so
    pass them top-to-bottom here and they are reversed."""
    order = []
    for side in ("L", "R", "T", "B"):
        group = [p for p in pins if p[2] == side]
        if side in ("L", "R"):
            group = list(reversed(group))
        order += group
    icpins = [elm.IcPin(name=n, pin=num, side=s, anchorname=a) for n, num, s, a in order]
    kw = dict(pins=icpins, pinspacing=spacing, edgepadH=0.4, edgepadW=0.4, lsize=FS, plblsize=6.5,
              leadlen=0.6)
    if w:
        kw["w"] = w
    e = elm.Ic(**kw).right().anchor(at_pin).at(at).label(label, loc=loc, fontsize=FS)
    return d.add(e)


def svg_page(d):
    svg = d.get_imagedata("svg")
    src = fitz.open(stream=svg, filetype="svg")
    return fitz.open("pdf", src.convert_to_pdf())


# --------------------------------------------------------------------------- page helpers

def page_frame(doc, subtitle, sheet):
    p = doc.new_page(width=W, height=H)
    p.insert_font(fontname="ar", fontfile="C:/Windows/Fonts/arial.ttf")
    p.insert_font(fontname="arb", fontfile="C:/Windows/Fonts/arialbd.ttf")
    p.insert_text((36, 46), "ZeroSub · 125 kHz RFID module", fontname="arb", fontsize=18, color=DARK)
    p.insert_text((36, 63), "Flipper Zero front-end on the CardputerZero EXT header  —  " + subtitle,
                  fontname="ar", fontsize=10, color=GREY)
    p.draw_line((36, 71), (806, 71), color=BLUE, width=1.4)
    # title block
    x0, y0, x1, y1 = 548, 522, 806, 570
    p.draw_rect(fitz.Rect(x0, y0, x1, y1), color=DARK, width=0.7)
    xm, ym = 700, (y0 + y1) / 2
    p.draw_line((xm, y0), (xm, y1), color=DARK, width=0.5)
    p.draw_line((x0, ym), (x1, ym), color=DARK, width=0.5)
    cells = [((x0, y0), "PROJECT", "125 kHz RFID module"), ((xm, y0), "REVISION / DATE", REV),
             ((x0, ym), "FIRMWARE", FIRMWARE), ((xm, ym), "SHEET", f"{sheet} of {SHEETS}")]
    for (cx, cy), head, val in cells:
        p.insert_text((cx + 5, cy + 8), head, fontname="ar", fontsize=5.5, color=GREY)
        p.insert_text((cx + 5, cy + 19), val, fontname="arb" if head == "PROJECT" else "ar",
                      fontsize=7.5 if len(val) > 24 else 8.5, color=DARK)
    return p


def box(p, rect):
    p.draw_rect(fitz.Rect(*rect), color=LINE, width=0.8, radius=0.015)


def section(p, d, at, title, maxw=None):
    """Places drawing d with its top-left at `at`, at the common SCALE (shrunk only if maxw)."""
    pdf = svg_page(d)
    r = pdf[0].rect
    s = SCALE
    if maxw and r.width * s > maxw:
        s = maxw / r.width
        print(f"  note: '{title}' shrunk to {s:.3f}", file=sys.stderr)
    x, y = at
    target = fitz.Rect(x, y + 10, x + r.width * s, y + 10 + r.height * s)
    p.show_pdf_page(target, pdf, 0)
    p.insert_text((x, y + 4), title, fontname="ar", fontsize=6.5, color=BLUE)
    return target


CSS = """
* { font-family: sans-serif; color: #1a1f29; }
p { font-size: 7.6px; line-height: 1.3; margin: 0 0 4px 0; }
h3 { font-size: 9px; margin: 0 0 5px 0; letter-spacing: 0.5px; }
h4 { font-size: 8px; margin: 6px 0 3px 0; color: #2a78e6; }
table { border-collapse: collapse; width: 100%; }
td, th { font-size: 6.9px; padding: 1.6px 3px; border-bottom: 0.5px solid #c8ccd2; vertical-align: top;
         text-align: left; }
th { color: #667080; font-weight: normal; border-bottom: 0.8px solid #1a1f29; }
.mono { font-family: monospace; }
"""


def html(p, rect, body):
    spare, _ = p.insert_htmlbox(fitz.Rect(*rect), body, css=CSS)
    if spare < 0:
        print(f"  WARNING: text did not fit in {rect}", file=sys.stderr)


def notes(p, items, cols=2, rect=(36, 448, 540, 572)):
    x0, y0, x1, y1 = rect
    html(p, (x0, y0, x1, y0 + 14), "<h3>NOTES</h3>")
    per = (len(items) + cols - 1) // cols
    cw = (x1 - x0 - 14 * (cols - 1)) / cols
    for c in range(cols):
        chunk = items[c * per:(c + 1) * per]
        body = "".join(f"<p><b>{n}. {head}</b> {text}</p>" for n, head, text in chunk)
        html(p, (x0 + c * (cw + 14), y0 + 16, x0 + c * (cw + 14) + cw, y1), body)


# --------------------------------------------------------------------------- sheet 1

def draw_header():
    d = new()
    pins = [
        ("G26", "1", "R", "p1"), ("5VIN", "2", "R", "p2"), ("G23", "3", "R", "p3"),
        ("GND", "4", "R", "p4"), ("G22", "5", "R", "p5"), ("5VOUT", "6", "R", "p6"),
        ("G11", "7", "R", "p7"), ("G2", "8", "R", "p8"), ("G10", "9", "R", "p9"),
        ("G3", "10", "R", "p10"), ("G9", "11", "R", "p11"), ("G15", "12", "R", "p12"),
        ("G7", "13", "R", "p13"), ("G14", "14", "R", "p14"),
    ]
    j = ic(d, "J1", pins, "p1", (0, 0), "J1  EXT 2×7, 2.54 mm\n(to CardputerZero)", w=2.6,
           spacing=0.75)
    text = {
        "p1": "PWR_EN → U1 EN", "p2": "not connected (5 V INPUT)", "p3": "MOD → U8 D (sheet 4)",
        "p4": None, "p5": "BCLK ← R111 (sheet 4)", "p6": "5V", "p7": "not connected (LCD SCLK)",
        "p8": "SDA → U9 (sheet 4, optional)", "p9": "not connected (LCD MOSI)",
        "p10": "SCL → U9 (sheet 4, optional)", "p11": "CARRIER_EN → U3",
        "p12": "DATA ← R109 (sheet 3)", "p13": "RATE_SEL → U7 S (sheet 4)", "p14": "TP14 (spare)",
    }
    for a, t in text.items():
        s = getattr(j, a)
        e = (s[0] + 1.6, s[1])
        if t is None:
            wire(d, s, e)
            d.add(elm.Ground().at(e).right())
            continue
        if t.startswith("not connected"):
            d.add(elm.NoConnect().right().at(s))
            d.add(elm.Label().at((s[0] + 0.5, s[1])).label(t, loc="right", fontsize=FS - 0.5))
            continue
        wire(d, s, e)
        term(d, e, t)
    return d


def draw_power():
    d = new()
    y = 0
    term(d, (0, y), "5V\n(EXT 6)", loc="left")
    wire(d, (0, y), (4.5, y))
    for x, lbl in ((1.5, "C101\n10 µF"), (3.0, "C102\n1 µF")):
        dot(d, (x, y))
        part(d, elm.Capacitor, (x, y), (x, y - 2.2), lbl)
        gnd(d, (x, y - 2.2))
    u1 = ic(d, "U1", [("VIN", "1", "L", "VIN"), ("EN", "3", "L", "EN"), ("VOUT", "5", "R", "VOUT"),
                      ("GND", "2", "B", "GND")], "VIN", (4.5, y), "U1  AP2112K-3.3", w=2.6, spacing=1.2)
    gnd(d, u1.GND)
    en = u1.EN
    term(d, (0, en[1] - 2.4), "PWR_EN\nEXT 1 (G26)", loc="left")
    wire(d, (0, en[1] - 2.4), (3.8, en[1] - 2.4), (3.8, en[1]), en)
    dot(d, (3.8, en[1] - 2.4))
    part(d, elm.Resistor, (2.3, en[1] - 2.4), (2.3, en[1] - 4.6), "R101\n100 k")
    dot(d, (2.3, en[1] - 2.4))
    gnd(d, (2.3, en[1] - 4.6))
    vo = u1.VOUT
    wire(d, vo, (vo[0] + 3.2, vo[1]))
    dot(d, (vo[0] + 1.4, vo[1]))
    part(d, elm.Capacitor, (vo[0] + 1.4, vo[1]), (vo[0] + 1.4, vo[1] - 2.2), "C103\n1 µF")
    gnd(d, (vo[0] + 1.4, vo[1] - 2.2))
    term(d, (vo[0] + 3.2, vo[1]), "3.3V  (logic, U2–U9)")
    # Flipper's analog supply filter: 3.3V -> R32 -> A3.3V
    ya = vo[1] - 3.6
    x0 = vo[0] + 0.4
    term(d, (x0, ya), "3.3V", loc="left")
    wire(d, (x0, ya), (x0 + 1.0, ya))
    part(d, elm.Resistor, (x0 + 1.0, ya), (x0 + 3.5, ya), "R32\n10 Ω")
    wire(d, (x0 + 3.5, ya), (x0 + 5.2, ya))
    for x, lbl in ((x0 + 0.6, "C52\n1 µF"), (x0 + 4.3, "C53\n1 µF")):
        dot(d, (x, ya))
        part(d, elm.Capacitor, (x, ya), (x, ya - 2.0), lbl)
        gnd(d, (x, ya - 2.0))
    term(d, (x0 + 5.2, ya), "A3.3V  (DA3–DA6)")
    return d


def draw_carrier():
    d = new()
    u2 = ic(d, "U2", [("φI (RS)", "11", "L", "RS"), ("φO (RTC)", "10", "L", "RTC"),
                      ("φO̅ (CTC)", "9", "L", "CTC"), ("MR", "12", "L", "MR"),
                      ("Q5 ÷32", "5", "R", "Q5"), ("VCC", "16", "T", "VCC"), ("GND", "8", "B", "GND")],
            "RS", (0, 0), "U2  74HC4060", w=3.4, spacing=1.1)
    rail(d, u2.VCC, "3.3V")
    gnd(d, u2.GND)
    rs, rtc = u2.RS, u2.RTC
    xa, xb, xc = rs[0] - 1.6, rs[0] - 4.6, rs[0] - 7.4
    wire(d, rs, (xc, rs[1]))
    dot(d, (xa, rs[1]))
    part(d, elm.Resistor, (xa, rs[1]), (xa, rtc[1]), "R102\n1 M", loc="bottom")
    wire(d, rtc, (xa, rtc[1]))
    dot(d, (xa, rtc[1]))
    part(d, elm.Resistor, (xa, rtc[1]), (xb, rtc[1]), "R103 2.2 k", loc="bottom")
    ylo = rtc[1] - 2.2
    wire(d, (xb, rtc[1]), (xb, ylo))
    wire(d, (xc, rs[1]), (xc, ylo))
    part(d, elm.Crystal, (xc, ylo), (xb, ylo), "Y1  4.000 MHz", loc="bottom")
    for x, lbl in ((xc, "C106\n22 pF"), (xb, "C107\n22 pF")):
        dot(d, (x, ylo))
        part(d, elm.Capacitor, (x, ylo), (x, ylo - 2.0), lbl)
        gnd(d, (x, ylo - 2.0))
    d.add(elm.NoConnect().right().at(u2.CTC))
    wire(d, u2.MR, (u2.MR[0] - 0.8, u2.MR[1]))
    d.add(elm.Ground().at((u2.MR[0] - 0.8, u2.MR[1])))
    q5 = u2.Q5
    g = d.add(logic.And(inputs=2).right().anchor("in1").at((q5[0] + 3.4, q5[1])).label(
        "U3  74LVC1G08", loc="top", ofst=0.3))
    wire(d, q5, g.in1)
    d.add(elm.Label().at((q5[0] + 1.6, q5[1] + 0.05)).label("125 kHz", loc="top", fontsize=FS - 1))
    xen = g.in2[0] - 0.8
    yen = g.in2[1] - 3.4
    wire(d, g.in2, (xen, g.in2[1]), (xen, yen))
    term(d, (xen, yen), "CARRIER_EN\nEXT 11 (G9)", loc="bottom")
    yr = g.in2[1] - 1.4
    dot(d, (xen, yr))
    part(d, elm.Resistor, (xen, yr), (xen + 2.4, yr), "R104 100 k", loc="bottom")
    gnd(d, (xen + 2.4, yr))
    wire(d, g.out, (g.out[0] + 1.2, g.out[1]))
    term(d, (g.out[0] + 1.2, g.out[1]), "RFID_OUT\n→ R29 (sheet 2)")
    return d


def sheet1(doc):
    p = page_frame(doc, "Schematic: header, power and carrier", 1)
    box(p, (36, 80, 806, 440))
    section(p, draw_header(), (50, 88), "EXT HEADER")
    section(p, draw_power(), (372, 88), "POWER")
    section(p, draw_carrier(), (372, 250), "CARRIER GENERATOR (replaces Flipper's TIM1 on RFID_OUT)")
    notes(p, [
        ("1", "Pin 2 is 5VIN.", "It feeds the CardputerZero: never connect it. Check the header's "
              "orientation and pin 1 against a real Cap before soldering."),
        ("2", "No hot-plugging.", "Power the CardputerZero off before fitting the module. Remove the "
              "Cap first: the module takes its place and uses its pins."),
        ("3", "Power.", "5 V comes from EXT 6 (switched by ext_5v_out, under 500 mA). G26 enables U1, "
              "like the Cap's POWER_EN; JP1 (solder jumper, open) can tie EN to 5V instead. R32 / C52 "
              "/ C53 make Flipper's quiet A3.3V for the analog parts."),
        ("4", "U2.", "Wire the crystal as in the 74HC4060 datasheet's crystal-oscillator figure. Pin "
              "numbers are TI CD74HC4060 (Q5 = ÷32 on pin 5); 4 MHz ÷ 32 = 125.000 kHz."),
        ("5", "U3.", "RFID_OUT = 125 kHz AND CARRIER_EN. Low holds the coil's driver end at GND: "
              "Flipper's emulate/idle state. R104 keeps it low while SPI0 owns G9."),
        ("6", "Decoupling.", "100 nF at every IC: C108 (U2), C109 (U3). C101 / C102 / C103 at U1's pins."),
    ])


# --------------------------------------------------------------------------- sheet 2

def draw_driver():
    d = new()
    top = 7.0
    # high side VT4 (P), low side VT6 (N)
    vt4 = d.add(elm.PFet().right().reverse().anchor("source").at((9.0, top)).label("VT4\nDMP2004TK", loc="right"))
    r12 = part(d, elm.Resistor, vt4.drain, (vt4.drain[0], vt4.drain[1] - 2.0), "R12\n4.7 Ω")
    drv = (vt4.drain[0], vt4.drain[1] - 2.0)
    dot(d, drv)
    part(d, elm.Resistor, drv, (drv[0], drv[1] - 2.0), "R24\n4.7 Ω")
    vt6 = d.add(elm.NFet().right().reverse().anchor("drain").at((drv[0], drv[1] - 2.0)).label(
        "VT6\nDMN2004TK", loc="right"))
    gnd(d, vt6.source)
    # gate bus
    bx = vt4.gate[0] - 1.0
    wire(d, vt4.gate, (bx, vt4.gate[1]), (bx, vt6.gate[1]), vt6.gate)
    xnode = (bx - 2.6, (vt4.gate[1] + vt6.gate[1]) / 2)
    wire(d, xnode, (bx, xnode[1]))
    dot(d, (bx, xnode[1]))
    dot(d, xnode)
    # inverter VT5 with R9 pull-up
    part(d, elm.Resistor, (xnode[0], top), xnode, "R9\n510 Ω")
    vt5 = d.add(elm.NFet().right().reverse().anchor("drain").at((xnode[0], xnode[1] - 1.6)).label(
        "VT5\nDMN2004TK", loc="right"))
    wire(d, xnode, vt5.drain)
    gnd(d, vt5.source)
    gx = vt5.gate[0] - 1.2
    part(d, elm.Resistor, (gx - 2.4, vt5.gate[1]), (gx, vt5.gate[1]), "R29 51 Ω")
    wire(d, (gx, vt5.gate[1]), vt5.gate)
    dot(d, (gx, vt5.gate[1]))
    part(d, elm.Resistor, (gx, vt5.gate[1]), (gx, vt5.gate[1] - 2.2), "R22\n10 k")
    gnd(d, (gx, vt5.gate[1] - 2.2))
    term(d, (gx - 2.4, vt5.gate[1]), "RFID_OUT\n← U3 (sheet 1)", loc="left")
    # 5V rail
    term(d, (xnode[0] - 1.6, top), "5V", loc="left")
    wire(d, (xnode[0] - 1.6, top), (vt4.source[0] + 6.0, top))
    dot(d, (xnode[0], top))
    dot(d, vt4.source)
    for x, lbl in ((vt4.source[0] + 4.2, "C104\n22 µF"), (vt4.source[0] + 6.0, "C105\n100 nF")):
        if x < vt4.source[0] + 5.0:
            dot(d, (x, top))
        part(d, elm.Capacitor, (x, top), (x, top - 2.0), lbl)
        gnd(d, (x, top - 2.0))
    # antenna: DRV -> X9 -> L -> X8 -> ANT ; C44 // C51 (DNP) // R25 (DNP) to GND
    xa = drv[0] + 4.6
    wire(d, drv, (xa, drv[1]))
    term(d, (drv[0] + 1.6, drv[1] + 0.0), "")
    d.add(elm.Label().at((drv[0] + 1.6, drv[1] + 0.35)).label("AR1 (DRV)", loc="top", fontsize=FS - 1))
    d.add(elm.Dot(radius=0.07).at((xa, drv[1])).label("X9", loc="right", fontsize=FS - 1))
    ya = drv[1] - 3.4
    d.add(elm.Inductor2(loops=4).endpoints((xa, drv[1]), (xa, ya)).label(
        "L1  antenna\n≈ 490 µH (Flipper)\nbetween X9 and X8", loc="bottom"))
    d.add(elm.Dot(radius=0.07).at((xa, ya)).label("X8", loc="left", fontsize=FS - 1))
    xe = xa + 5.6
    wire(d, (xa, ya), (xe, ya))
    caps = ((xa + 1.4, elm.Capacitor, "C44\n3.3 nF\nC0G 100 V"), (xa + 2.9, elm.Capacitor, "C51\nDNP"),
            (xa + 4.3, elm.Resistor, "R25\nDNP"))
    for x, kind, lbl in caps:
        dot(d, (x, ya))
        part(d, kind, (x, ya), (x, ya - 2.2), lbl, loc="bottom")
        gnd(d, (x, ya - 2.2))
    term(d, (xe, ya), "ANT  → VD5 (this sheet)\n         → R37 (sheet 4)")
    d.add(elm.Label().at((xa + 0.4, ya + 0.4)).label("AR2 (ANT)", loc="right", fontsize=FS - 1))
    return d


def draw_envelope():
    d = new()
    y = 0
    term(d, (0, y), "ANT", loc="left")
    part(d, elm.Resistor, (0, y), (2.2, y), "R16 0 Ω")
    part(d, elm.Diode, (2.2, y), (4.6, y), "VD5\n1N4148")
    xe = 4.6
    wire(d, (xe, y), (xe + 9.5, y))
    dot(d, (xe, y))
    xs = (xe + 0.0, xe + 1.7, xe + 3.4)
    part(d, elm.Resistor, (xs[0], y), (xs[0], y - 2.4), "R26\n330 k", loc="bottom")
    gnd(d, (xs[0], y - 2.4))
    dot(d, (xs[1], y))
    part(d, elm.Zener, (xs[1], y - 2.4), (xs[1], y), "VD7\n33 V", loc="bottom")
    gnd(d, (xs[1], y - 2.4))
    dot(d, (xs[2], y))
    part(d, elm.Capacitor, (xs[2], y), (xs[2], y - 2.4), "C46\n10 nF\n100 V", loc="bottom")
    gnd(d, (xs[2], y - 2.4))
    d.add(elm.Label().at((xs[2], y + 0.3)).label("ENV (DET)", loc="top", fontsize=FS - 1))
    # load modulation: below the ENV parts, gate chain running left underneath them
    xl = xe + 7.6
    dot(d, (xl, y))
    part(d, elm.Resistor, (xl, y), (xl, y - 4.4), "R38\n330 Ω")
    vt3 = d.add(elm.NFet().right().reverse().anchor("drain").at((xl, y - 4.4)).label(
        "VT3  DMN5L06TK (50 V)", loc="right"))
    gnd(d, vt3.source)
    g = vt3.gate
    xg = g[0] - 2.6
    part(d, elm.Resistor, (xg, g[1]), g, "R7 220 Ω", loc="bottom")
    dot(d, (xg, g[1]))
    part(d, elm.Resistor, (xg - 2.6, g[1]), (xg, g[1]), "R6 220 Ω", loc="bottom")
    part(d, elm.Resistor, (xg, g[1]), (xg, g[1] - 2.2), "R113\n100 k", loc="bottom")
    gnd(d, (xg, g[1] - 2.2))
    term(d, (xg - 2.6, g[1]), "RFID_PULL\n← U8 Q (sheet 4)", loc="left")
    term(d, (xe + 9.5, y), "ENV\n→ R17 (sheet 3)")
    return d


def sheet2(doc):
    p = page_frame(doc, "Schematic: driver, antenna, envelope and load (Flipper)", 2)
    box(p, (36, 80, 806, 440))
    section(p, draw_driver(), (50, 88), "DRIVER AND ANTENNA (Flipper VT4 / VT5 / VT6)")
    section(p, draw_envelope(), (470, 88), "ENVELOPE AND LOAD MODULATION (Flipper VD5 / VT3)")
    notes(p, [
        ("1", "Copied from Flipper.", "Every part on this sheet keeps Flipper's reference and value, "
              "except R113 (new gate pull-down; Flipper's RFID_PULL pin is never left floating)."),
        ("2", "Reading.", "RFID_OUT toggles at 125 kHz; VT5 inverts it to 5 V and VT4 / VT6 drive "
              "R12 / R24, L1 and C44 in series. ANT reaches tens of volts; VD7 clamps ENV at 33 V."),
        ("3", "Emulating.", "RFID_OUT stays low, so VT6 holds X9 at GND and L1 with C44 rings with the "
              "reader's field. VT3 loads ENV, and through VD5 the antenna, while RFID_PULL is high."),
        ("4", "Antenna.", "C44 3.3 nF matches Flipper's ≈ 490 µH coil. For another coil, "
              "C44 + C51 = 1.62 × 10⁻¹² / L. R25 is a damping spot, not fitted."),
        ("5", "Voltages.", "VD5 sees ≈ 60 V reverse: 1N4148, never a Schottky. C44 / C51 C0G 100 V, "
              "C46 100 V. VT3 must stand 33 V (DMN5L06TK: 50 V)."),
        ("6", "Layout.", "Keep 5V → C104 / C105 → VT4 / VT6 → R12 / R24 → L1 → C44 → GND short and "
              "wide. Flipper ties C46 to its iButton pin, held low during RFID; here it goes to GND."),
    ])


# --------------------------------------------------------------------------- sheet 3

def opamp(d, at_in2, label, flip=False):
    return d.add(elm.Opamp(leads=True, flip=flip).right().anchor("in2").at(at_in2).label(label, loc="bottom",
                                                                                ofst=0.15))


def mfb(d, x, y, rin, rf, r2, c1, cf, name):
    """Flipper's inverting multiple-feedback low-pass stage, input at (x, y). Returns output point."""
    part(d, elm.Resistor, (x, y), (x + 2.2, y), rin)
    n = (x + 2.2, y)
    dot(d, n)
    part(d, elm.Capacitor, n, (n[0], n[1] - 2.2), c1, loc="bottom")
    gnd(d, (n[0], n[1] - 2.2))
    part(d, elm.Resistor, n, (n[0] + 2.2, y), r2)
    m = (n[0] + 2.2, y)
    dot(d, m)
    u = d.add(elm.Opamp(leads=True).right().anchor("in1").at((m[0] + 0.8, y)).label(name, loc="bottom", ofst=0.15))
    wire(d, m, u.in1)
    wire(d, u.in2, (u.in2[0] - 0.6, u.in2[1]))
    term(d, (u.in2[0] - 0.6, u.in2[1]), "1.65V", loc="left")
    o = u.out
    yt1, yt2 = y + 2.0, y + 3.6
    wire(d, (m[0], y), (m[0], yt1))
    part(d, elm.Capacitor, (m[0], yt1), (o[0] + 0.5, yt1), cf)
    wire(d, (o[0] + 0.5, yt1), (o[0] + 0.5, o[1]), o)
    dot(d, (o[0] + 0.5, o[1]))
    dot(d, (m[0], yt1))
    wire(d, n, (n[0], yt2))
    part(d, elm.Resistor, (n[0], yt2), (o[0] + 0.5, yt2), rf)
    wire(d, (o[0] + 0.5, yt2), (o[0] + 0.5, yt1))
    return (o[0] + 0.5, o[1])


def draw_amp():
    d = new()
    y = 0
    term(d, (0, y), "ENV", loc="left")
    part(d, elm.Resistor, (0, y), (2.2, y), "R17 5.1 k")
    a = (2.2, y)
    dot(d, a)
    part(d, elm.Capacitor, a, (a[0], y - 2.2), "C49\n1 nF", loc="bottom")
    gnd(d, (a[0], y - 2.2))
    part(d, elm.Capacitor, a, (4.6, y), "C41 220 nF")
    b = (4.6, y)
    dot(d, b)
    part(d, elm.Resistor, b, (b[0], y - 2.4), "R27\n1 M", loc="bottom")
    term(d, (b[0], y - 2.4), "1.65V", loc="bottom")
    u = opamp(d, (b[0] + 1.6, y), "DA3A  LMV358\n(3 + / 2 − / 1 out)")
    wire(d, b, u.in2)
    i1 = u.in1
    k = (i1[0] - 0.6, i1[1])
    wire(d, i1, k)
    dot(d, k)
    ytop = i1[1] + 2.0
    wire(d, k, (k[0], ytop))
    o = u.out
    xo = o[0] + 0.5
    part(d, elm.Resistor, (k[0], ytop), (xo, ytop), "R8 4.7 k  (C39 DNP across)")
    wire(d, (xo, ytop), (xo, o[1]), o)
    dot(d, (xo, o[1]))
    part(d, elm.Resistor, (k[0], ytop), (k[0], ytop + 2.2), "R10\n1 k", loc="bottom")
    dot(d, (k[0], ytop))
    term(d, (k[0], ytop + 2.2), "1.65V", loc="top")
    o2 = mfb(d, xo, o[1], "R14 1 k", "R11 10 k", "R15 1 k", "C42\n4.7 nF", "C38 100 pF",
             "DA4A  LMV358\n(3 + / 2 − / 1 out)")
    o3 = mfb(d, o2[0], o2[1], "R19 1 k", "R13 10 k", "R23 1 k", "C43\n4.7 nF", "C40 100 pF",
             "DA4B  LMV358\n(5 + / 6 − / 7 out)")
    yo = o3[1]
    wire(d, o3, (o3[0] + 0.6, yo))
    part(d, elm.Resistor, (o3[0] + 0.6, yo), (o3[0] + 3.0, yo), "R28 33 k")
    r = (o3[0] + 3.0, yo)
    dot(d, r)
    part(d, elm.Capacitor, r, (r[0], yo - 2.2), "C50\n100 pF", loc="bottom")
    gnd(d, (r[0], yo - 2.2))
    r2 = (r[0] + 1.6, yo)
    wire(d, r, r2)
    dot(d, r2)
    part(d, elm.Resistor, r2, (r2[0], yo - 2.2), "R30\n20 k", loc="bottom")
    gnd(d, (r2[0], yo - 2.2))
    term(d, (r2[0] + 1.6, yo), "RFID_RF_IN\n→ DA6 + (below)")
    wire(d, r2, (r2[0] + 1.6, yo))
    return d


def draw_ref():
    d = new()
    term(d, (0, 2.6), "A3.3V", loc="top")
    part(d, elm.Resistor, (0, 2.6), (0, 0), "R31\n33 k")
    dot(d, (0, 0))
    part(d, elm.Resistor, (0, 0), (0, -2.6), "R33\n33 k")
    gnd(d, (0, -2.6))
    wire(d, (0, 0), (1.6, 0))
    dot(d, (1.6, 0))
    part(d, elm.Capacitor, (1.6, 0), (1.6, -2.2), "C54\n1 µF", loc="bottom")
    gnd(d, (1.6, -2.2))
    u = opamp(d, (3.4, 0), "DA3B  LMV358\n(5 + / 6 − / 7 out)")
    wire(d, (1.6, 0), u.in2)
    o = u.out
    wire(d, o, (o[0] + 1.6, o[1]))
    dot(d, (o[0] + 0.6, o[1]))
    wire(d, (o[0] + 0.6, o[1]), (o[0] + 0.6, u.in1[1] + 1.2), (u.in1[0] - 0.5, u.in1[1] + 1.2),
         (u.in1[0] - 0.5, u.in1[1]), u.in1)
    term(d, (o[0] + 1.6, o[1]), "1.65V")
    return d


def draw_slicer():
    """flip=True puts + (in2) on top: RF_IN and hysteresis above, the reference below."""
    d = new()
    u = d.add(elm.Opamp(leads=True, flip=True).right().anchor("in2").at((4.4, 0)).label(
        "DA6  LMV331\n(1 + / 3 − / 4 out, open drain)", loc="bottom", ofst=(1.8, 0.15)))
    term(d, (0, 0), "RFID_RF_IN", loc="left")
    wire(d, (0, 0), u.in2)
    n = (u.in2[0] - 0.8, 0)
    dot(d, n)
    o = u.out
    yt = 2.0
    wire(d, n, (n[0], yt))
    part(d, elm.Resistor, (n[0], yt), (o[0] + 0.8, yt), "R107 1 M (hysteresis)")
    wire(d, (o[0] + 0.8, yt), (o[0] + 0.8, o[1]))
    dot(d, (o[0] + 0.8, o[1]))
    xp = o[0] + 2.2
    dot(d, (xp, o[1]))
    part(d, elm.Resistor, (xp, o[1]), (xp, o[1] + 2.6), "R108\n10 k", loc="bottom")
    rail(d, (xp, o[1] + 2.6), "3.3V")
    wire(d, o, (o[0] + 3.0, o[1]))
    part(d, elm.Resistor, (o[0] + 3.0, o[1]), (o[0] + 5.4, o[1]), "R109 1 k")
    term(d, (o[0] + 5.4, o[1]), "DATA\nEXT 12 (G15)")
    # reference: the same 33 k / 20 k divider as R28 / R30, fed from 1.65V
    i1 = u.in1
    m = (i1[0] - 2.2, i1[1])
    c = (i1[0] - 0.8, i1[1])
    wire(d, i1, m)
    dot(d, m)
    dot(d, c)
    part(d, elm.Resistor, (m[0] - 2.6, i1[1]), m, "R105 33 k", loc="bottom")
    term(d, (m[0] - 2.6, i1[1]), "1.65V", loc="left")
    part(d, elm.Resistor, m, (m[0], i1[1] - 2.2), "R106\n20 k")
    gnd(d, (m[0], i1[1] - 2.2))
    part(d, elm.Capacitor, c, (c[0], i1[1] - 2.2), "C110\n100 nF", loc="bottom")
    gnd(d, (c[0], i1[1] - 2.2))
    return d


def sheet3(doc):
    p = page_frame(doc, "Schematic: read amplifier and data comparator", 3)
    box(p, (36, 80, 806, 440))
    section(p, draw_amp(), (46, 88), "READ AMPLIFIER (Flipper DA3A, DA4A, DA4B)", maxw=750)
    section(p, draw_ref(), (46, 292), "1.65 V REFERENCE (Flipper DA3B)")
    section(p, draw_slicer(), (330, 292),
            "DATA COMPARATOR (new: replaces Flipper's STM32 COMP1 on RFID_RF_IN)")
    notes(p, [
        ("1", "Copied from Flipper.", "R17 … R30, C38 … C50, DA3, DA4 and the 1.65 V reference are "
              "Flipper's parts and values. Only DA6 and R105 – R109, C110 are new."),
        ("2", "Gain and bandwidth.", "DA3A ×5.7, then two inverting multiple-feedback low-pass stages "
              "of ×10 each (≈ 73 kHz): ≈ ×570 overall, non-inverting. C41 / R27 block DC."),
        ("3", "Threshold.", "R28 / R30 shift the 1.65 V bias to ≈ 0.62 V for Flipper's comparator "
              "(½ VREFINT). R105 / R106 make the same 0.62 V from 1.65 V, so DA6 tracks the bias."),
        ("4", "DATA.", "Low while the tag loads the field (envelope dips). Open-drain DA6 with R108 "
              "pull-up; R109 protects G15. R107 gives ≈ 40 mV hysteresis, like COMP1's 'high'."),
        ("5", "Supplies.", "DA3 / DA4: LMV358, pin 8 = A3.3V, pin 4 = GND, C56 / C55 100 nF. DA6: "
              "LMV331, pin 5 = A3.3V, pin 2 = GND, C111 100 nF."),
        ("6", "Probing.", "Flipper's DET point is ENV (sheet 2). Watch DA4B pin 7 and DATA when "
              "a fob is on the coil."),
    ])


# --------------------------------------------------------------------------- sheet 4

def draw_carrier_cmp():
    d = new()
    term(d, (0, 0), "ANT", loc="left")
    part(d, elm.Resistor, (0, 0), (2.4, 0), "R37 330 k")
    u = d.add(elm.Opamp(leads=True, flip=True).right().anchor("in2").at((3.4, 0)).label(
        "DA5  LMV331\n(1 + / 3 − / 4 out,\nopen drain)", loc="bottom", ofst=0.15))
    wire(d, (2.4, 0), u.in2)
    dot(d, (2.8, 0))
    o = u.out
    yt = 2.2
    wire(d, (2.8, 0), (2.8, yt))
    part(d, elm.Resistor, (2.8, yt), (o[0] + 0.8, yt), "R36 DNP (hysteresis)")
    wire(d, (o[0] + 0.8, yt), (o[0] + 0.8, o[1]))
    wire(d, u.in1, (u.in1[0] - 0.6, u.in1[1]))
    gnd(d, (u.in1[0] - 0.6, u.in1[1]))
    wire(d, o, (o[0] + 3.4, o[1]))
    dot(d, (o[0] + 0.8, o[1]))
    dot(d, (o[0] + 2.0, o[1]))
    part(d, elm.Resistor, (o[0] + 2.0, o[1]), (o[0] + 2.0, o[1] + 2.4), "R34\n10 k")
    rail(d, (o[0] + 2.0, o[1] + 2.4), "3.3V")
    term(d, (o[0] + 3.4, o[1]), "RFID_CARRIER\n→ U6 CP")
    return d


def draw_bitclock():
    d = new()
    term(d, (0, 0), "RFID_CARRIER", loc="left")
    u6 = ic(d, "U6", [("CP", "10", "L", "CP"), ("MR", "11", "L", "MR"), ("Q4 ÷16", "5", "R", "Q4"),
                      ("Q5 ÷32", "3", "R", "Q5"), ("VCC", "16", "T", "VCC"), ("GND", "8", "B", "GND")],
            "CP", (1.0, 0), "U6  74HC4040", w=3.0, spacing=1.2)
    wire(d, (0, 0), u6.CP)
    rail(d, u6.VCC, "3.3V")
    gnd(d, u6.GND)
    wire(d, u6.MR, (u6.MR[0] - 0.6, u6.MR[1]))
    gnd(d, (u6.MR[0] - 0.6, u6.MR[1]))
    q4, q5 = u6.Q4, u6.Q5
    x7 = q4[0] + 3.4
    u7 = ic(d, "U7", [("I0", "3", "L", "I0"), ("I1", "1", "L", "I1"), ("S", "6", "L", "S"),
                      ("Y", "4", "R", "Y"), ("VCC", "5", "T", "VCC"), ("GND", "2", "B", "GND")],
            "I0", (x7, q4[1]), "U7  74LVC1G157", w=2.4, spacing=1.2)
    wire(d, q4, u7.I0)
    wire(d, q5, (q5[0] + 1.2, q5[1]), (q5[0] + 1.2, u7.I1[1]), u7.I1)
    rail(d, u7.VCC, "3.3V")
    gnd(d, u7.GND)
    s = u7.S
    xs = s[0] - 1.4
    wire(d, s, (xs, s[1]))
    dot(d, (xs, s[1]))
    wire(d, (xs, s[1]), (xs, s[1] - 2.6))
    term(d, (xs, s[1] - 2.6), "RATE_SEL\nEXT 13 (G7)\nhigh = RF/64", loc="bottom")
    part(d, elm.Resistor, (xs - 1.6, s[1] - 1.2), (xs - 1.6, s[1] + 1.2), "R110\n100 k", loc="bottom")
    wire(d, (xs - 1.6, s[1] - 1.2), (xs - 1.6, s[1] - 1.6), (xs, s[1] - 1.6))
    dot(d, (xs, s[1] - 1.6))
    rail(d, (xs - 1.6, s[1] + 1.2), "3.3V")
    y = u7.Y
    xb = y[0] + 1.4
    wire(d, y, (xb, y[1]))
    dot(d, (xb, y[1]))
    d.add(elm.Label().at((y[0] + 0.1, y[1] + 0.3)).label("BCLK", loc="right", fontsize=FS - 1))
    part(d, elm.Resistor, (xb, y[1]), (xb, y[1] - 2.6), "R111\n1 k", loc="bottom")
    term(d, (xb, y[1] - 2.6), "BCLK\nEXT 5 (G22)", loc="bottom")
    x8 = xb + 3.2
    u8 = ic(d, "U8", [("D", "2", "L", "D"), ("CLK", "1", "L", "CLK"), ("Q", "5", "R", "Q"),
                      ("/Q", "3", "R", "QN"), ("/PRE", "7", "T", "PRE"), ("/CLR", "6", "B", "CLR")],
            "CLK", (x8, y[1]), "U8  74LVC1G74", w=2.6, spacing=1.4)
    wire(d, (xb, y[1]), u8.CLK)
    rail(d, u8.PRE, "3.3V")
    term(d, u8.CLR, "3.3V", loc="bottom")
    d.add(elm.NoConnect().right().at(u8.QN))
    dd = u8.D
    xd = dd[0] - 1.0
    wire(d, dd, (xd, dd[1]), (xd, dd[1] + 2.2))
    dot(d, (xd, dd[1] + 1.0))
    term(d, (xd, dd[1] + 2.2), "MOD\nEXT 3 (G23)", loc="top")
    part(d, elm.Resistor, (xd, dd[1] + 1.0), (xd - 2.4, dd[1] + 1.0), "R112 100 k")
    gnd(d, (xd - 2.4, dd[1] + 1.0))
    q = u8.Q
    wire(d, q, (q[0] + 1.2, q[1]))
    term(d, (q[0] + 1.2, q[1]), "RFID_PULL\n→ R6 (sheet 2)")
    return d


def draw_eeprom():
    d = new()
    u9 = ic(d, "U9", [("SDA", "5", "L", "SDA"), ("SCL", "6", "L", "SCL"), ("WP", "7", "R", "WP"),
                      ("A0–A2", "1–3", "R", "A"), ("VCC", "8", "T", "VCC"), ("GND", "4", "B", "GND")],
            "SDA", (2.4, 0), "U9  24C02, 0x50 (DNP)", w=2.6, spacing=1.2)
    wire(d, (0, 0), u9.SDA)
    term(d, (0, 0), "SDA  EXT 8 (G2)", loc="left")
    wire(d, (0, u9.SCL[1]), u9.SCL)
    term(d, (0, u9.SCL[1]), "SCL  EXT 10 (G3)", loc="left")
    rail(d, u9.VCC, "3.3V")
    gnd(d, u9.GND)
    wire(d, u9.WP, (u9.WP[0] + 0.8, u9.WP[1]))
    d.add(elm.Vdd().at((u9.WP[0] + 0.8, u9.WP[1])).label("3.3V", fontsize=FS - 0.5))
    wire(d, u9.A, (u9.A[0] + 0.8, u9.A[1]))
    gnd(d, (u9.A[0] + 0.8, u9.A[1]))
    return d


def sheet4(doc):
    p = page_frame(doc, "Schematic: carrier recovery, bit clock, sync and ID", 4)
    box(p, (36, 80, 806, 440))
    section(p, draw_carrier_cmp(), (50, 88), "CARRIER RECOVERY (Flipper DA5, RFID_CARRIER)")
    section(p, draw_eeprom(), (470, 96), "ID EEPROM (optional, not fitted)")
    section(p, draw_bitclock(), (50, 250),
            "BIT CLOCK AND SYNCHRONISED MODULATION (new: replaces Flipper's TIM2 counting RFID_CARRIER)",
            maxw=740)
    notes(p, [
        ("1", "DA5 is Flipper's.", "It squares the antenna voltage into RFID_CARRIER (− at GND, no "
              "hysteresis; R36 is a spot for some). While emulating that is the reader's carrier."),
        ("2", "U6 counts reader cycles.", "÷16 (pin 5) is the RF/32 half-bit, ÷32 (pin 3) the RF/64 "
              "half-bit. Pin names are TI CD74HC4040 (Q1 = ÷2); NXP numbers them from Q0."),
        ("3", "U8 paces the Pi.", "On each rising BCLK edge U8 copies MOD to RFID_PULL. The Pi writes "
              "the next half-bit after each edge and has a whole half-bit (256 / 128 µs) to do it."),
        ("4", "BCLK.", "Edges present = a reader is near; its frequency is 32 × BCLK at RF/64. R111 "
              "protects G22 if the NFC SPI overlay (CS2 on G22) is loaded."),
        ("5", "RATE_SEL.", "High, or SPI0 holding G7 as an idle-high CS, selects RF/64 (R110 pull-up). "
              "Low selects RF/32. R112 keeps MOD low when the Pi does not drive it."),
        ("6", "Decoupling and U9.", "C112 (U6), C113 (U7), C114 (U8), C45 (DA5) 100 nF. U9 lets "
              "ZeroSub recognise the module; the CardputerZero already pulls the I2C bus up."),
    ])


# --------------------------------------------------------------------------- text sheets

def table(head, rows, widths=None):
    th = "".join(f"<th>{h}</th>" for h in head)
    trs = "".join("<tr>" + "".join(f"<td>{c}</td>" for c in r) + "</tr>" for r in rows)
    return f"<table><tr>{th}</tr>{trs}</table>"


PARTS = [
    ("J1", "1", "2×7 header, 2.54 mm", "Matches the Cap connector", "Check gender and pin 1 against a Cap."),
    ("U1", "1", "AP2112K-3.3TRG1", "LDO 600 mA with EN, SOT-23-5", "Enabled by G26."),
    ("R32, C52, C53", "1/2", "10 Ω / 1 µF", "Flipper", "A3.3V filter for the analog parts."),
    ("C101, C102, C103", "3", "10 µF / 1 µF / 1 µF", "X5R, 10 V", "5 V in, U1 in, U1 out."),
    ("U2, Y1", "1/1", "74HC4060 + 4.000 MHz", "SOIC-16, HC-49 / 3225", "Carrier: ÷32 = 125.000 kHz."),
    ("R102, R103, C106, C107", "", "1 M / 2.2 k / 22 pF / 22 pF", "", "Crystal oscillator, per datasheet."),
    ("U3", "1", "74LVC1G08", "SOT-23-5", "Carrier gate."),
    ("R29, R22", "1/1", "51 Ω / 10 k", "Flipper", "VT5 gate resistor / pull-down."),
    ("VT5, VT6", "2", "DMN2004TK-7", "N-MOSFET 20 V, SOT-523 (Flipper)", "Inverter / low side."),
    ("VT4", "1", "DMP2004TK-7", "P-MOSFET 20 V, SOT-523 (Flipper)", "High side."),
    ("R9", "1", "510 Ω", "Flipper", "Inverter pull-up to 5 V."),
    ("R12, R24", "2", "4.7 Ω", "0805 (Flipper)", "Coil current and shoot-through limit."),
    ("C104, C105", "2", "22 µF / 100 nF", "", "Right at VT4 / VT6."),
    ("L1", "1", "125 kHz antenna ≈ 490 µH", "Flipper-like; between X8 and X9", "Other L: retune C44 / C51."),
    ("C44, C51", "1/0", "3.3 nF / DNP", "C0G 100 V, 1206 (Flipper)", "Resonance; C51 trims."),
    ("R25", "0", "DNP", "Flipper", "Damping spot."),
    ("R16, VD5", "1/1", "0 Ω / 1N4148", "Flipper", "Envelope detector; 1N4148 for ≈ 60 V reverse."),
    ("R26, VD7, C46", "1/1/1", "330 k / MM3Z33 / 10 nF", "Flipper; C46 100 V", "ENV hold, 33 V clamp."),
    ("R6, R7, VT3, R38", "", "220 Ω / 220 Ω / DMN5L06TK-7 / 330 Ω", "Flipper", "Load modulation; VT3 50 V."),
    ("R113", "1", "100 k", "new", "VT3 gate pull-down."),
    ("R17, C49, C41, R27", "", "5.1 k / 1 nF / 220 nF / 1 M", "Flipper", "Low-pass and DC block."),
    ("VD4, VD8, C39", "0", "DNP", "Flipper", "Input clamps, stage-1 feedback cap."),
    ("DA3, DA4", "2", "LMV358AIDGKR", "Dual op-amp, VSSOP-8 (Flipper)", "C56, C55 100 nF."),
    ("R10, R8", "1/1", "1 k / 4.7 k", "Flipper", "DA3A gain ×5.7."),
    ("R14, R15, R11, C42, C38", "", "1 k / 1 k / 10 k / 4.7 nF / 100 pF", "Flipper", "DA4A MFB ×10."),
    ("R19, R23, R13, C43, C40", "", "1 k / 1 k / 10 k / 4.7 nF / 100 pF", "Flipper", "DA4B MFB ×10."),
    ("R28, R30, C50", "", "33 k / 20 k / 100 pF", "Flipper", "RFID_RF_IN at ≈ 0.62 V bias."),
    ("R31, R33, C54", "", "33 k / 33 k / 1 µF", "Flipper", "1.65 V reference (DA3B)."),
    ("DA5", "1", "LMV331IDCKR", "Comparator, SC70-5 (Flipper)", "Carrier recovery; C45 100 nF."),
    ("R37, R34, R36", "1/1/0", "330 k / 10 k / DNP", "Flipper", "Input, pull-up, hysteresis spot."),
    ("DA6", "1", "LMV331IDCKR", "new, same part as DA5", "Data comparator; C111 100 nF."),
    ("R105, R106, C110", "", "33 k / 20 k / 100 nF", "new", "0.62 V threshold from 1.65 V."),
    ("R107, R108, R109", "", "1 M / 10 k / 1 k", "new", "Hysteresis, pull-up, G15 protection."),
    ("U6", "1", "74HC4040", "SOIC-16", "Divides RFID_CARRIER; C112 100 nF."),
    ("U7, R110", "1/1", "74LVC1G157 / 100 k", "SOT-23-6", "RF/32 or RF/64; C113 100 nF."),
    ("U8, R112", "1/1", "74LVC1G74 / 100 k", "SM8 / VSSOP-8", "Synchronised MOD; C114 100 nF."),
    ("R111", "1", "1 k", "new", "BCLK to G22."),
    ("R101, R104", "2", "100 k", "new", "PWR_EN, CARRIER_EN pull-downs."),
    ("U9", "0", "24C02 (DNP)", "SOIC-8 / SOT-23-5", "Optional module ID at 0x50; C115 100 nF."),
    ("TP", "", "Test pads", "", "AR1 (DRV), AR2 (ANT), DET (ENV), 1.65V, DA4B out, DATA, RFID_CARRIER, BCLK, 125 kHz, TP14."),
]


def sheet5(doc):
    p = page_frame(doc, "Parts list", 5)
    half = (len(PARTS) + 1) // 2
    head = ["Ref", "Qty", "Value / part", "Package / source", "Notes"]
    html(p, (36, 84, 418, 515), table(head, PARTS[:half]))
    html(p, (428, 84, 806, 515), table(head, PARTS[half:]))
    html(p, (36, 522, 540, 572),
         "<p><b>Sources.</b> “Flipper” parts and values are from Flipper Zero's RFID schematic "
         "(sheet 2 of 4, 8/3/2022). “new” parts replace what Flipper's STM32 does in hardware, or adapt "
         "the module to the CardputerZero. Check every pinout against the datasheet of the exact part "
         "and package bought before layout.</p>")


def sheet6(doc):
    p = page_frame(doc, "Connections, pin states and tuning", 6)
    conn = [
        ("1", "G26", "PWR_EN", "out", "U1 EN, R101 pull-down", "Cap POWER_EN; CapPower drives it."),
        ("2", "5VIN", "—", "—", "<b>not connected</b>", "An input into the CardputerZero."),
        ("3", "G23", "MOD", "out", "U8 D, R112 pull-down", "Next half-bit."),
        ("4", "GND", "GND", "—", "all grounds", ""),
        ("5", "G22", "BCLK", "in", "U7 Y via R111", "Field detect, frequency, pacing."),
        ("6", "5VOUT", "5V", "—", "U1, VT4, R9", "ext_5v_out must be on."),
        ("7, 9", "G11, G10", "—", "—", "not connected", "LCD SPI bus."),
        ("8, 10", "G2, G3", "SDA, SCL", "i/o", "U9 (optional)", "Shared I2C1."),
        ("11", "G9", "CARRIER_EN", "out", "U3, R104 pull-down", "High = field on."),
        ("12", "G15", "DATA", "in", "DA6 via R109", "Low = tag loading."),
        ("13", "G7", "RATE_SEL", "out", "U7 S, R110 pull-up", "High = RF/64."),
        ("14", "G14", "—", "—", "TP14", "Spare."),
    ]
    html(p, (36, 80, 520, 290), "<h3>EXT HEADER</h3>" + table(
        ["EXT", "GPIO", "Signal", "Pi", "Module side", "Notes"], conn))
    states = [
        ("App closed / pins free", "low", "low", "low", "high", "3.3 V off, X9 at GND: no field, no load."),
        ("Read", "high", "high", "low", "—", "125 kHz field; DATA carries the tag; BCLK ignored."),
        ("Wait for reader", "high", "low", "low", "high", "Coil rings with a reader; BCLK edges appear."),
        ("Emulate RF/64", "high", "low", "half-bits", "high", "VT3 switches every 32 reader cycles."),
        ("Emulate RF/32", "high", "low", "half-bits", "low", "Every 16 reader cycles."),
        ("T5577 write (later)", "high", "gaps", "low", "—", "The Pi gates the carrier; unproven."),
    ]
    html(p, (36, 300, 520, 440), "<h3>MODES AND PIN STATES</h3>" + table(
        ["State", "PWR_EN", "CARRIER_EN", "MOD", "RATE_SEL", "What happens"], states))
    tune = [("345 µH", "4.70 nF", "4.7 nF"), ("390 µH", "4.16 nF", "3.3 nF + 820 pF"),
            ("490 µH (Flipper)", "3.31 nF", "3.3 nF"), ("680 µH", "2.38 nF", "2.2 nF + 180 pF"),
            ("1 mH", "1.62 nF", "1.5 nF + 120 pF")]
    html(p, (540, 80, 806, 250), "<h3>C44 / C51 TUNING</h3>"
         "<p>C44 + C51 = 1.62 × 10⁻¹² / L1 for 125 kHz. Tune on Read with the module plugged in: "
         "trim for the highest DC voltage at DET (ENV).</p>" + table(["L1", "C", "Build it from"], tune))
    html(p, (540, 262, 806, 520), "<h3>SETTINGS (PLANNED)</h3>"
         "<p>ZeroSub does not support rev E yet. The planned <span class='mono'>[rfid]</span> keys:</p>"
         "<p class='mono'>gpio_chip=/dev/gpiochip0<br>carrier_gpio=9<br>modulation_gpio=23<br>"
         "bitclock_gpio=22<br>reader_gpio=15<br>rate_gpio=7</p>"
         "<p><span class='mono'>carrier_uart</span>, <span class='mono'>field_gpio</span> and "
         "<span class='mono'>relay_gpio</span> go away, and so do the <span class='mono'>enable_uart</span> "
         "and serial-console steps. G9 and G7 are SPI0 pins: the app takes them with pinctrl and restores "
         "them, as it does with G14 / G15 today. If the kernel holds G7 as CE1, the module stays on RF/64.</p>")


def sheet7(doc):
    p = page_frame(doc, "Theory and bring-up", 7)
    html(p, (36, 80, 410, 515), """
<h3>HOW IT WORKS</h3>
<p>The analog front-end is Flipper Zero's, part for part. Flipper's STM32 does three jobs in hardware
that a Linux GPIO cannot: it makes the 125 kHz carrier with a timer, compares the amplified envelope
with its internal comparator, and while emulating clocks a timer from the reader's own carrier so its
modulation counts reader cycles. Rev E does those jobs with logic chips.</p>
<p><b>Reading.</b> U2 makes 125.000 kHz from a crystal; with CARRIER_EN high it reaches VT5, and VT4 / VT6
drive the antenna (L1, C44) in series resonance. A tag near the coil loads the field by a few percent. VD5
and C46 follow the envelope, DA3 / DA4 filter and amplify it about 570 times, and DA6 slices it into
DATA, whose edges ZeroSub timestamps and decodes.</p>
<p><b>Emulating.</b> CARRIER_EN is low, so VT6 holds the driver end of L1 at GND and L1 / C44 ring with a
reader's field. DA5 squares that into RFID_CARRIER, U6 divides it by 32 (or 16) into BCLK, and on each
rising BCLK edge U8 copies MOD to VT3's gate. The Pi only has to write the next half-bit sometime inside
the current one; U8 applies it exactly on the reader's 32nd cycle, as Flipper's TIM2 does.</p>
<p><b>Field detect.</b> No reader, no RFID_CARRIER, no BCLK edges. With a reader, BCLK runs at about 3.9 kHz,
and 32 × its rate is the reader's frequency.</p>
<p><b>Limits.</b> Emulation covers ASK tags only: EM4100 and other Manchester / biphase tags at RF/32 and
RF/64. HID (FSK) and Indala (PSK) need modulation every few carrier cycles, which needs an MCU. The read
chain is Flipper's, so reading FSK in software stays possible.</p>""")
    html(p, (430, 80, 806, 515), """
<h3>BENCH BRING-UP</h3>
<p>You need: an EM4100 fob, a USB 125 kHz reader that types the ID, a multimeter and ideally a scope.</p>
<p><b>1. Power.</b> Module fitted, CardputerZero on, ext_5v_out and G26 high: 3.3 V at U1, A3.3V after R32,
1.65 V at DA3B pin 7, 125 kHz at U2 pin 5.</p>
<p><b>2. Carrier.</b> CARRIER_EN high: a 0–5 V square at AR1 (DRV), a large sine at AR2 (ANT), DC at DET
rising to tens of volts (VD7 clamps at 33 V).</p>
<p><b>3. Tune.</b> Trim C44 / C51 for the highest DC at DET.</p>
<p><b>4. Read.</b> Hold the fob on the coil: DA4B pin 7 and DATA should show the tag's bit pattern
(EM4100: 2–4 kHz edges).</p>
<p><b>5. Reader detect.</b> CARRIER_EN low, coil on the USB reader: RFID_CARRIER at the reader's frequency,
BCLK at 1/32 of it.</p>
<p><b>6. Emulate.</b> Drive MOD from the Pi on BCLK edges with an EM4100 frame and watch the reader. If it
stays silent: check RFID_PULL toggles on BCLK edges, invert the polarity, then lower R38.</p>
<h4>Open points</h4>
<p>How quickly the CM0 can answer a BCLK edge from user space (deadline 256 µs at RF/64, 128 µs at RF/32);
whether G9 and G7 can be taken from SPI0 while the LCD uses it; the real L1 and ANT amplitude.</p>
<p><b>Status:</b> a plan. Nothing here has been built or measured, and ZeroSub has no rev E support yet.</p>""")


def main():
    doc = fitz.open()
    for s in (sheet1, sheet2, sheet3, sheet4, sheet5, sheet6, sheet7):
        s(doc)
    doc.set_metadata({"title": "ZeroSub 125 kHz RFID module, rev E", "producer": "PyMuPDF + schemdraw"})
    doc.save(os.path.abspath(OUT), garbage=4, deflate=True)
    print("wrote", os.path.abspath(OUT))


if __name__ == "__main__":
    main()
