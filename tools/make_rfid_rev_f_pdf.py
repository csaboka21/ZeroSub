"""Builds docs/rfid-125khz-module-rev-f.pdf, the rev F 125 kHz RFID module schematic.

The analog front-end is copied from Flipper Zero's RFID sheet (Flipper Devices, "RFID schematic",
sheet 2 of 4, 8/3/2022) and keeps Flipper's reference designators. Rev F replaces rev E's logic
chips with an STM32G071 (U10) that does the timing and talks to the CardputerZero over I2C.
Parts added for the CardputerZero are numbered from 101; rev F's new parts from 114.
Only the schematic values come from Flipper: no Flipper firmware code is used.

Needs Python with schemdraw 0.17 (0.18+ needs Python 3.9) and PyMuPDF:
    pip install "schemdraw==0.17" pymupdf
    python tools/make_rfid_rev_f_pdf.py
"""
from __future__ import annotations

import os
import sys

import fitz
import schemdraw
import schemdraw.elements as elm
import schemdraw.logic as logic

schemdraw.use("svg")

OUT = os.path.join(os.path.dirname(__file__), "..", "docs", "rfid-125khz-module-rev-f.pdf")
REV = "Rev F  ·  2026-12-18"
FIRMWARE = "Not supported yet (MCU + ZeroSub)"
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
    p.insert_text((36, 63), "Flipper Zero front-end + STM32G071 on I2C, CardputerZero EXT header  —  " + subtitle,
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
        "p1": "PWR_EN → U1 EN", "p2": "not connected (5 V INPUT)",
        "p3": "NRST → U10 (sheet 2)", "p4": None, "p5": "IRQ ← U10 PB5 (sheet 2)",
        "p6": "5V", "p7": "not connected (LCD SCLK)", "p8": "SDA ↔ U10 PB7 (sheet 2)",
        "p9": "not connected (LCD MOSI)", "p10": "SCL → U10 PB6 (sheet 2)",
        "p11": "TP11 (spare; SPI0 MISO)", "p12": "TP12 (spare; Grove RX)",
        "p13": "TP13 (spare; SPI0 CE1)", "p14": "TP14 (spare; Grove TX)",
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
    term(d, (vo[0] + 3.2, vo[1]), "3.3V  (U10, DA5 pull-up R34)")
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
    term(d, (x0 + 5.2, ya), "A3.3V  (DA3, DA4, DA5)")
    return d


def sheet1(doc):
    p = page_frame(doc, "Schematic: header and power", 1)
    box(p, (36, 80, 806, 440))
    section(p, draw_header(), (50, 88), "EXT HEADER")
    section(p, draw_power(), (372, 88), "POWER")
    html(p, (372, 300, 790, 430), """
<h3>WHAT CHANGED FROM REV E</h3>
<p>The analog front-end (sheets 3 and 4) is still Flipper's, part for part. The logic that rev E used to
stand in for Flipper's STM32 is gone: U2 / Y1 (carrier), U3 (gate), U6 / U7 (bit clock), U8 (sync
flip-flop), DA6 (data comparator), U9 (ID EEPROM) and their resistors. U10, an STM32G071, does those jobs
with the same peripherals Flipper uses (sheet 2) and talks to ZeroSub over I2C.</p>
<p>The header now carries only power, I2C, an interrupt and the MCU's reset. G7, G9, G14 and G15 are free,
so the module no longer touches SPI0 or the Grove UART.</p>""")
    notes(p, [
        ("1", "Pin 2 is 5VIN.", "It feeds the CardputerZero: never connect it. Check the header's "
              "orientation and pin 1 against a real Cap before soldering."),
        ("2", "No hot-plugging.", "Power the CardputerZero off before fitting the module. Remove the "
              "Cap first: the module takes its place."),
        ("3", "Power.", "5 V comes from EXT 6 (switched by ext_5v_out, under 500 mA). G26 enables U1, "
              "like the Cap's POWER_EN; JP1 (solder jumper, open) can tie EN to 5V instead. R32 / C52 "
              "/ C53 make Flipper's quiet A3.3V for the analog parts."),
        ("4", "Module off = invisible.", "With U1 off, U10 is unpowered. Its I2C, IRQ and NRST pins are "
              "5 V tolerant (FT), with no diode to VDD, so the shared I2C1 bus and G22 / G23 are not "
              "loaded. DS12232 allows VDD + 4 V on FT pins, i.e. 4 V with VDD at 0 V."),
        ("5", "Shared I2C1.", "The keyboard (0x34), RTC (0x32), IMU (0x68), codec (0x10) and IO "
              "expander (0x4F) are on the same bus. The module adds no pull-ups; it answers at 0x2F."),
        ("6", "Spare pins.", "TP11 – TP14 are pads only. G15 can later carry U10's debug UART."),
    ])


# --------------------------------------------------------------------------- sheet 2

def draw_mcu():
    d = new()
    pins = [
        ("PA1  COMP1_INP", "8", "L", "RFIN"), ("PA15  TIM2_ETR", "26", "L", "ETR"),
        ("PA13  SWDIO", "24", "L", "SWDIO"), ("PA14-BOOT0  SWCLK", "25", "L", "SWCLK"),
        ("PF2-NRST", "6", "L", "NRST"),
        ("PA7  TIM1_CH1N", "14", "R", "OUT"), ("PA2  TIM2_CH3", "9", "R", "PULL"),
        ("PB7  I2C1_SDA", "31", "R", "SDA"), ("PB6  I2C1_SCL", "30", "R", "SCL"),
        ("PB5  IRQ (open drain)", "29", "R", "IRQ"), ("PB4  LED", "28", "R", "LED"),
        ("PA9  USART1_TX", "19", "R", "TX"),
        ("VDD/VDDA", "4", "T", "VDD"), ("VSS/VSSA", "5", "B", "VSS"),
    ]
    u = ic(d, "U10", pins, "RFIN", (0, 0), "", w=6.4, spacing=1.3)
    d.add(elm.Label().at((u.VSS[0] + 3.4, u.VSS[1] + 0.15)).label(
        "U10  STM32G071KBT6  (LQFP32)", fontsize=FS))
    rail(d, u.VDD, "3.3V")
    gnd(d, u.VSS)
    # left side
    for a, t in (("RFIN", "RFID_RF_IN\n← R28 / R30 (sheet 4)"), ("ETR", "RFID_CARRIER\n← DA5 (sheet 4)"),
                 ("SWDIO", "SWDIO  J2-2"), ("SWCLK", "SWCLK  J2-3")):
        s = getattr(u, a)
        wire(d, s, (s[0] - 2.0, s[1]))
        term(d, (s[0] - 2.0, s[1]), t, loc="left")
    n = u.NRST
    k = (n[0] - 1.2, n[1])
    wire(d, n, k)
    dot(d, k)
    part(d, elm.Capacitor, k, (k[0], k[1] - 2.0), "C116\n100 nF", loc="bottom")
    gnd(d, (k[0], k[1] - 2.0))
    part(d, elm.Resistor, (k[0] - 2.6, k[1]), k, "R114 1 k", loc="top")
    dot(d, (k[0] - 2.6, k[1]))
    wire(d, (k[0] - 2.6, k[1]), (k[0] - 3.4, k[1]))
    term(d, (k[0] - 3.4, k[1]), "NRST\nEXT 3 (G23)\nJ2-4", loc="left")
    # right side
    for a, t in (("OUT", "RFID_OUT  → R29 (sheet 3)"), ("PULL", "RFID_PULL  → R6 (sheet 3)"),
                 ("SDA", "SDA  EXT 8 (G2)"), ("SCL", "SCL  EXT 10 (G3)"), ("TX", "TP_TX  (debug UART)")):
        s = getattr(u, a)
        wire(d, s, (s[0] + 2.0, s[1]))
        term(d, (s[0] + 2.0, s[1]), t)
    s = u.IRQ
    part(d, elm.Resistor, s, (s[0] + 2.4, s[1]), "R111 1 k")
    term(d, (s[0] + 2.4, s[1]), "IRQ  EXT 5 (G22)\n(Pi pull-up, low = frame ready)")
    s = u.LED
    part(d, elm.Resistor, s, (s[0] + 2.4, s[1]), "R115 1 k", loc="bottom")
    d.add(elm.LED().endpoints((s[0] + 2.4, s[1]), (s[0] + 4.6, s[1])).label("D101", loc="bottom"))
    d.add(elm.Ground().at((s[0] + 4.6, s[1])))
    return d


def draw_support():
    d = new()
    y = 0
    rail(d, (0, y), "3.3V")
    wire(d, (0, y), (3.0, y))
    for x, lbl in ((1.2, "C117\n100 nF"), (3.0, "C118\n4.7 µF")):
        dot(d, (x, y))
        part(d, elm.Capacitor, (x, y), (x, y - 2.0), lbl, loc="bottom")
        gnd(d, (x, y - 2.0))
    j = ic(d, "J2", [("3.3V", "1", "R", "v"), ("SWDIO", "2", "R", "dio"), ("SWCLK", "3", "R", "clk"),
                     ("NRST", "4", "R", "rst"), ("GND", "5", "R", "g")],
           "v", (1.0, y - 4.4), "J2  SWD pads (1×5, 2.54 mm)", w=2.6, spacing=0.9)
    for a, t in (("v", "3.3V"), ("dio", "U10 PA13"), ("clk", "U10 PA14"), ("rst", "U10 NRST")):
        s = getattr(j, a)
        wire(d, s, (s[0] + 1.4, s[1]))
        term(d, (s[0] + 1.4, s[1]), t)
    wire(d, j.g, (j.g[0] + 1.4, j.g[1]))
    d.add(elm.Ground().at((j.g[0] + 1.4, j.g[1])))
    return d


def sheet2(doc):
    p = page_frame(doc, "Schematic: STM32G071 timing engine", 2)
    box(p, (36, 80, 806, 440))
    section(p, draw_mcu(), (50, 88), "MCU (does the jobs of Flipper's STM32 in LF RFID)", maxw=560)
    section(p, draw_support(), (624, 88), "DECOUPLING (AT U10 PINS 4 / 5) AND SWD")
    notes(p, [
        ("1", "Pins checked against DS12232 Rev 5.", "PA7 AF2 = TIM1_CH1N, PA15 AF2 = TIM2_CH1_ETR, "
              "PA2 AF2 = TIM2_CH3 (Flipper uses TIM2_CH3 on PA2 too), PB6 / PB7 AF6 = I2C1, PA1 = "
              "COMP1_INP, PA9 AF1 = USART1_TX. GP version (KxT), not KxTN."),
        ("2", "Read.", "TIM1 runs 64 MHz / 512 = 125 kHz on PA7. COMP1 compares PA1 with ½ VREFINT "
              "(Flipper's threshold); its output goes inside the chip to TIM2's capture input, and DMA "
              "stores the edge times. PA15 is a plain input in this mode."),
        ("3", "Emulate.", "PA7 low (VT6 grounds the coil end). DA5's square of the reader's field clocks "
              "TIM2 on ETR; DMA reloads ARR / CCR3 from a table, so PA2 loads the coil on exact reader "
              "cycles: ASK, FSK and PSK alike."),
        ("4", "I2C link.", "Slave at 0x2F, NOSTRETCH (the Pi's controller mishandles clock stretching), "
              "DMA both ways. IRQ goes low when a frame is ready. See the rev F plan for the protocol."),
        ("5", "Reset and flashing.", "The Pi pulls NRST low through R114 and otherwise leaves G23 an "
              "input. A blank G071 starts its ROM bootloader, which ZeroSub can use over I2C; J2 is the "
              "fallback for an ST-LINK. C116 per ST's reset circuit."),
        ("6", "Clock.", "HSI16 + PLL = 64 MHz, no crystal. Its ±1 % is fine: emulation is clocked by the "
              "reader's carrier. D101 shows status; TP_TX is a debug log at 3.3 V."),
    ])


# --------------------------------------------------------------------------- sheet 3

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
    term(d, (gx - 2.4, vt5.gate[1]), "RFID_OUT\n← U10 PA7 (sheet 2)", loc="left")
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
    term(d, (xg - 2.6, g[1]), "RFID_PULL\n← U10 PA2 (sheet 2)", loc="left")
    term(d, (xe + 9.5, y), "ENV\n→ R17 (sheet 4)")
    return d


def sheet3(doc):
    p = page_frame(doc, "Schematic: driver, antenna, envelope and load (Flipper)", 3)
    box(p, (36, 80, 806, 440))
    section(p, draw_driver(), (50, 88), "DRIVER AND ANTENNA (Flipper VT4 / VT5 / VT6)")
    section(p, draw_envelope(), (470, 88), "ENVELOPE AND LOAD MODULATION (Flipper VD5 / VT3)")
    notes(p, [
        ("1", "Copied from Flipper.", "Every part on this sheet keeps Flipper's reference and value, "
              "except R113 (gate pull-down: U10's pins float while it is unpowered or in reset)."),
        ("2", "Reading.", "RFID_OUT (U10 TIM1) toggles at 125 kHz; VT5 inverts it to 5 V and VT4 / VT6 "
              "drive R12 / R24, L1 and C44 in series. ANT reaches tens of volts; VD7 clamps ENV at 33 V."),
        ("3", "Emulating.", "RFID_OUT stays low, so VT6 holds X9 at GND and L1 with C44 rings with the "
              "reader's field. VT3 loads ENV, and through VD5 the antenna, while RFID_PULL is high."),
        ("4", "Antenna.", "C44 3.3 nF matches Flipper's ≈ 490 µH coil. For another coil, "
              "C44 + C51 = 1.62 × 10⁻¹² / L. R25 is a damping spot, not fitted."),
        ("5", "Voltages.", "VD5 sees ≈ 60 V reverse: 1N4148, never a Schottky. C44 / C51 C0G 100 V, "
              "C46 100 V. VT3 must stand 33 V (DMN5L06TK: 50 V)."),
        ("6", "Layout.", "Keep 5V → C104 / C105 → VT4 / VT6 → R12 / R24 → L1 → C44 → GND short and "
              "wide, and away from U10 and the I2C lines. Flipper ties C46 to its iButton pin, held low "
              "during RFID; here it goes to GND."),
    ])


# --------------------------------------------------------------------------- sheet 4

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
    term(d, (r2[0] + 1.6, yo), "RFID_RF_IN\n→ U10 PA1 (sheet 2)")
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
    term(d, (o[0] + 3.4, o[1]), "RFID_CARRIER\n→ U10 PA15 (sheet 2)")
    return d



def sheet4(doc):
    p = page_frame(doc, "Schematic: read amplifier, reference and carrier recovery (Flipper)", 4)
    box(p, (36, 80, 806, 440))
    section(p, draw_amp(), (46, 88), "READ AMPLIFIER (Flipper DA3A, DA4A, DA4B)", maxw=750)
    section(p, draw_ref(), (46, 292), "1.65 V REFERENCE (Flipper DA3B)")
    section(p, draw_carrier_cmp(), (400, 292), "CARRIER RECOVERY (Flipper DA5, RFID_CARRIER)")
    notes(p, [
        ("1", "Copied from Flipper.", "Every part on this sheet is Flipper's, with Flipper's value. "
              "Rev E's DA6 data comparator is gone: U10's COMP1 does that job, as on Flipper."),
        ("2", "Gain and bandwidth.", "DA3A ×5.7, then two inverting multiple-feedback low-pass stages "
              "of ×10 each (≈ 73 kHz): ≈ ×570 overall, non-inverting. C41 / R27 block DC."),
        ("3", "Threshold.", "R28 / R30 shift the 1.65 V bias to ≈ 0.62 V, so U10's COMP1 can compare "
              "RFID_RF_IN with ½ VREFINT (≈ 0.6 V), exactly as Flipper's firmware does."),
        ("4", "Carrier recovery.", "DA5 squares the antenna voltage into RFID_CARRIER (− at GND; R36 is "
              "a hysteresis spot). While emulating that is the reader's carrier, which clocks TIM2."),
        ("5", "Supplies.", "DA3 / DA4: LMV358, pin 8 = A3.3V, pin 4 = GND, C56 / C55 100 nF. DA5: "
              "LMV331, pin 5 = A3.3V, pin 2 = GND, C45 100 nF. R34 pulls RFID_CARRIER to 3.3V."),
        ("6", "Probing.", "Flipper's DET point is ENV (sheet 3). Watch DA4B pin 7 and RFID_RF_IN with "
              "a fob on the coil, and RFID_CARRIER with the coil on a reader."),
    ])


# --------------------------------------------------------------------------- text sheets

def table(head, rows, widths=None):
    th = "".join(f"<th>{h}</th>" for h in head)
    trs = "".join("<tr>" + "".join(f"<td>{c}</td>" for c in r) + "</tr>" for r in rows)
    return f"<table><tr>{th}</tr>{trs}</table>"


PARTS = [
    ("J1", "1", "2×7 header, 2.54 mm", "Matches the Cap connector", "Check gender and pin 1 against a Cap."),
    ("U1", "1", "AP2112K-3.3TRG1", "LDO 600 mA with EN, SOT-23-5", "Enabled by G26."),
    ("R101", "1", "100 k", "rev E", "PWR_EN pull-down."),
    ("C101, C102, C103", "3", "10 µF / 1 µF / 1 µF", "X5R, 10 V", "5 V in, U1 in, U1 out."),
    ("R32, C52, C53", "1/2", "10 Ω / 1 µF", "Flipper", "A3.3V filter for the analog parts."),
    ("U10", "1", "STM32G071KBT6", "LQFP32, GP version (not …TxN)", "Timing engine, I2C slave 0x2F."),
    ("C117, C118", "2", "100 nF / 4.7 µF", "X7R / X5R", "At U10 VDD/VDDA (pin 4)."),
    ("R114, C116", "1/1", "1 k / 100 nF", "new", "NRST from G23; reset filter."),
    ("R111", "1", "1 k", "rev E", "IRQ to G22."),
    ("R115, D101", "1/1", "1 k / LED 0603", "new", "Status LED on PB4."),
    ("J2", "1", "1×5 pads, 2.54 mm", "new", "SWD: 3.3V, SWDIO, SWCLK, NRST, GND."),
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
    ("R113", "1", "100 k", "rev E", "VT3 gate pull-down."),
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
    ("TP", "", "Test pads", "", "AR1 (DRV), AR2 (ANT), DET (ENV), 1.65V, DA4B out, RFID_RF_IN, "
     "RFID_CARRIER, RFID_OUT, RFID_PULL, TP_TX, TP11 – TP14."),
]


def sheet5(doc):
    p = page_frame(doc, "Parts list", 5)
    half = (len(PARTS) + 1) // 2
    head = ["Ref", "Qty", "Value / part", "Package / source", "Notes"]
    html(p, (36, 84, 418, 515), table(head, PARTS[:half]))
    html(p, (428, 84, 806, 515), table(head, PARTS[half:]))
    html(p, (36, 522, 540, 572),
         "<p><b>Sources.</b> “Flipper” parts and values are from Flipper Zero's RFID schematic "
         "(sheet 2 of 4, 8/3/2022). “rev E” parts keep their rev E numbers; rev E's R102 – R110, R112, "
         "C106 – C115, U2 – U9, Y1 and DA6 are removed. Check every pinout against the datasheet of the "
         "exact part and package bought before layout.</p>")


def sheet6(doc):
    p = page_frame(doc, "Connections, MCU pins, modes and tuning", 6)
    conn = [
        ("1", "G26", "PWR_EN", "out", "U1 EN, R101 pull-down", "Cap POWER_EN; CapPower drives it."),
        ("2", "5VIN", "—", "—", "<b>not connected</b>", "An input into the CardputerZero."),
        ("3", "G23", "NRST", "out*", "U10 NRST via R114", "*Only ever low or input."),
        ("4", "GND", "GND", "—", "all grounds", ""),
        ("5", "G22", "IRQ", "in", "U10 PB5 via R111", "Pi pull-up; low = frame ready."),
        ("6", "5VOUT", "5V", "—", "U1, VT4, R9", "ext_5v_out must be on."),
        ("7, 9", "G11, G10", "—", "—", "not connected", "LCD SPI bus."),
        ("8, 10", "G2, G3", "SDA, SCL", "i/o", "U10 PB7, PB6", "Shared I2C1; address 0x2F."),
        ("11 – 14", "G9, G15, G7, G14", "—", "—", "TP11 – TP14", "Free (SPI0, Grove UART)."),
    ]
    html(p, (36, 80, 520, 250), "<h3>EXT HEADER</h3>" + table(
        ["EXT", "GPIO", "Signal", "Pi", "Module side", "Notes"], conn))
    mcu = [
        ("8", "PA1", "analog", "COMP1_INP", "RFID_RF_IN (R28 / R30)"),
        ("26", "PA15", "AF2", "TIM2_CH1_ETR", "RFID_CARRIER (DA5)"),
        ("14", "PA7", "AF2", "TIM1_CH1N", "RFID_OUT → R29"),
        ("9", "PA2", "AF2", "TIM2_CH3", "RFID_PULL → R6"),
        ("31 / 30", "PB7 / PB6", "AF6", "I2C1 SDA / SCL", "EXT 8 / 10 (FT_fa)"),
        ("29", "PB5", "GPIO OD", "—", "IRQ → R111 → EXT 5 (FT)"),
        ("28", "PB4", "GPIO", "—", "D101 status LED"),
        ("19", "PA9", "AF1", "USART1_TX", "TP_TX debug"),
        ("24 / 25", "PA13 / PA14", "AF0", "SWDIO / SWCLK", "J2"),
        ("6 / 4 / 5", "NRST / VDD / VSS", "—", "—", "R114, C116 / 3.3V / GND"),
    ]
    html(p, (36, 258, 520, 440), "<h3>U10 PIN MAP (DS12232 REV 5, LQFP32 GP)</h3>" + table(
        ["Pin", "Port", "Mode", "Function", "Net"], mcu))
    states = [
        ("Off", "off", "—", "—", "U10 unpowered; bus and G22 / G23 untouched."),
        ("Idle", "low", "low", "off", "Powered, answering I2C, no field."),
        ("Read", "125 kHz", "low", "COMP1 → TIM2 IC", "Edges stream up as EDGES / FSK_RUNS / PSK_EVENTS."),
        ("Emulate", "low", "table", "TIM2 on ETR", "VT3 switches on exact reader cycles."),
        ("T5577 write", "gaps", "low", "—", "TIM1 gated per the gap table, then read back."),
    ]
    html(p, (540, 80, 806, 250), "<h3>MODES</h3>" + table(
        ["Mode", "RFID_OUT", "RFID_PULL", "TIM2", "What happens"], states))
    tune = [("345 µH", "4.70 nF", "4.7 nF"), ("390 µH", "4.16 nF", "3.3 nF + 820 pF"),
            ("490 µH (Flipper)", "3.31 nF", "3.3 nF"), ("680 µH", "2.38 nF", "2.2 nF + 180 pF"),
            ("1 mH", "1.62 nF", "1.5 nF + 120 pF")]
    html(p, (540, 262, 806, 440), "<h3>C44 / C51 TUNING</h3>"
         "<p>C44 + C51 = 1.62 × 10⁻¹² / L1 for 125 kHz. Tune in Read mode with the module plugged in: "
         "trim for the highest DC voltage at DET (ENV).</p>" + table(["L1", "C", "Build it from"], tune))
    html(p, (36, 448, 540, 572), "<h3>SETTINGS (PLANNED)</h3>"
         "<p class='mono'>[rfid] backend=module · module_bus=/dev/i2c-1 · module_address=0x2F · "
         "irq_gpio=22 · reset_gpio=23 · power_gpio=26 · module_frame=128</p>"
         "<p>The rev C keys (carrier_uart, field_gpio, relay_gpio, modulation_gpio, reader_gpio) stay only "
         "for <span class='mono'>backend=gpio</span>. No enable_uart or serial-console changes are needed.</p>")


def sheet7(doc):
    p = page_frame(doc, "Theory and bring-up", 7)
    html(p, (36, 80, 410, 515), """
<h3>HOW IT WORKS</h3>
<p>The analog front-end is Flipper Zero's, part for part. Flipper's STM32 does three jobs in hardware: it
makes the 125 kHz carrier with a timer, compares the amplified envelope with its internal comparator, and
while emulating clocks a timer from the reader's own carrier so its modulation counts reader cycles. Rev F
gives those jobs to U10, an STM32G071 with the same peripherals, and keeps every protocol in ZeroSub.</p>
<p><b>Reading.</b> TIM1 drives RFID_OUT at 125 kHz; VT4 / VT6 drive L1 and C44 in series resonance. A tag
loads the field by a few percent. VD5 / C46 follow the envelope, DA3 / DA4 amplify it about 570 times, and
COMP1 slices it. TIM2 timestamps each edge in hardware; U10 sends the timings to ZeroSub over I2C, which
decodes them.</p>
<p><b>Emulating.</b> RFID_OUT stays low, so L1 / C44 ring with a reader's field. DA5 squares it into
RFID_CARRIER, which clocks TIM2. ZeroSub uploads one tag frame as a table of (period, pulse, repeat) in
reader cycles; DMA feeds it to TIM2, whose CH3 drives VT3. One mechanism covers ASK (EM4100), FSK (HID) and
PSK (Indala).</p>
<p><b>Writing.</b> T5577 tags are programmed by switching the carrier off for short gaps. ZeroSub sends the
gap table; TIM1 is gated to the cycle, then U10 reads the block back for checking.</p>
<p><b>Link.</b> I2C slave 0x2F, no clock stretching. Every read returns U10's prepared outbox frame;
IRQ low says one is waiting. If ZeroSub goes silent for 2 s, U10 turns the carrier off.</p>""")
    html(p, (430, 80, 806, 515), """
<h3>BENCH BRING-UP</h3>
<p>You need: an EM4100 fob, a HID fob, a T5577 blank, a USB 125 kHz reader, an ST-LINK (or a NUCLEO-G071RB)
and ideally a scope.</p>
<p><b>0. Breadboard first.</b> A NUCLEO-G071RB can stand in for U10 + J2, wired to the analog parts of
sheets 3 – 4. Remove the Nucleo's I2C pull-ups if any are fitted, and share GND.</p>
<p><b>1. Power.</b> ext_5v_out and G26 high: 3.3 V at U1, A3.3V after R32, 1.65 V at DA3B pin 7.</p>
<p><b>2. Link.</b> U10 answers at 0x2F; the keyboard must keep working while ZeroSub polls it. With G26 low,
the bus must still work (module invisible).</p>
<p><b>3. Carrier and tune.</b> Read mode: 125 kHz at PA7, a 0–5 V square at AR1, a large sine at AR2. Trim
C44 / C51 for the highest DC at DET.</p>
<p><b>4. Read.</b> EM4100 fob on the coil: edges on RFID_RF_IN, ID in ZeroSub. Then HID.</p>
<p><b>5. Emulate.</b> Coil on the USB reader: RFID_CARRIER at the reader's frequency, then an EM4100 ID
typed by the reader. If it stays silent: check RFID_PULL, invert the table, then lower R38.</p>
<p><b>6. Write.</b> Clone onto a T5577 and read it back.</p>
<h4>Open points</h4>
<p>The I2C1 bus speed and keyboard lag; the G071 ROM bootloader's I2C address (AN2606) and whether it
stretches the clock; the real L1 and ANT amplitude; U1's current budget.</p>
<p><b>Status:</b> a plan. Nothing here has been built or measured. The MCU firmware and ZeroSub support
are not written yet.</p>""")


def main():
    doc = fitz.open()
    for s in (sheet1, sheet2, sheet3, sheet4, sheet5, sheet6, sheet7):
        s(doc)
    doc.set_metadata({"title": "ZeroSub 125 kHz RFID module, rev F", "producer": "PyMuPDF + schemdraw"})
    doc.save(os.path.abspath(OUT), garbage=4, deflate=True)
    print("wrote", os.path.abspath(OUT))


if __name__ == "__main__":
    main()
