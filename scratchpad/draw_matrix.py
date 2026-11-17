"""Draw the matrix wiring: current board, option A, option B.

Pin assignments come from the firmware headers, and the "current" diagram is
checked against the pixel-walk CSV, so a transcription slip can't reach a figure.

Usage: draw_matrix.py <repo root> <output dir>
"""
import base64
import csv
import re
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import schemdraw
import schemdraw.elements as elm

ROOT, OUT = Path(sys.argv[1]), Path(sys.argv[2])
OUT.mkdir(exist_ok=True)

macros = dict(re.findall(r"#define ([LR]\d) (\d+)", (ROOT / "vmoji-fw/led-matrix.h").read_text()))
pins_h = (ROOT / "vmoji-fw/board_pins.h").read_text()


def pin_list(func):
    body = re.search(func + r"\(void\).*?\{\s*(.*?)\s*\};", pins_h, re.S).group(1)
    return re.findall(r"\b[LR]\d\b", body)


COLS, ROWS = pin_list("board_col_pins"), pin_list("board_row_pins")
assert len(COLS) == len(ROWS) == 8 and len(set(COLS + ROWS)) == 16

KEEP, ADD, BRIDGE, NONE, UNKNOWN = "keep", "add", "bridge", "none", "unknown"
INK, GREEN, BLUE, RED, AMBER = "#222222", "#1a7f37", "#0b5cad", "#c62828", "#d98a00"
LED_FILL = {0: RED, 1: GREEN, 2: AMBER}

CURRENT = {p: (UNKNOWN if p[0] == "R" else NONE) for p in COLS + ROWS}
OPTION_A = {**{p: (KEEP if p[0] == "R" else ADD) for p in ROWS},
            **{p: (BRIDGE if p[0] == "R" else NONE) for p in COLS}}
OPTION_B = {**{p: (KEEP if p[0] == "R" else ADD) for p in COLS},
            **{p: (BRIDGE if p[0] == "R" else NONE) for p in ROWS}}


def has_resistor(state):
    return state in (KEEP, ADD, UNKNOWN)


def path_count(wiring, r, c):
    return has_resistor(wiring[ROWS[r]]) + has_resistor(wiring[COLS[c]])


# The current diagram must reproduce the measured walk: 0/1/2 resistors -> 5/3/2.
walk = list(csv.DictReader(open(ROOT / "tools/dashboard/pixel-walk.csv")))
assert len(walk) == 64
for line in walk:
    r, c = int(line["row"]), int(line["col"])
    assert macros[ROWS[r]] == line["row_gpio"] and macros[COLS[c]] == line["col_gpio"]
    assert {0: 5, 1: 3, 2: 2}[path_count(CURRENT, r, c)] == int(line["score"])
for wiring in (OPTION_A, OPTION_B):
    assert all(path_count(wiring, r, c) == 1 for r in range(8) for c in range(8))
print("checks passed: pins match headers and CSV; current reproduces all 64 scores;",
      "options give every LED exactly one resistor")

DX, DY = 2.5, 2.1
X0, Y0 = 8.0, 0.0  # first column line x, first row line y


def text(d, xy, s, size=11, color=INK, halign="center", valign="center"):
    d += elm.Label().at(xy).label(s, loc="center", fontsize=size, color=color,
                                  halign=halign, valign=valign)


def feed(d, start, end, state, ohms, horizontal):
    """The piece between the Pico pin and the matrix pin, labelled with what to do."""
    br = " " if horizontal else "\n"
    if state == NONE:
        d += elm.Line().at(start).to(end).color(RED if ohms is None else INK)
        tag, color = (f"no{br}resistor", RED) if ohms is None else ("wire", INK)
    elif state == BRIDGE:
        d += elm.Line().at(start).to(end).color(BLUE).linewidth(3)
        tag, color = f"replace{br}with wire", BLUE
    else:
        color = {KEEP: INK, ADD: GREEN, UNKNOWN: INK}[state]
        d += elm.Resistor().at(start).to(end).color(color)
        tag = {KEEP: f"keep if{br}{ohms}", ADD: f"ADD{br}{ohms}", UNKNOWN: f"resistor,{br}value ?"}[state]
    if horizontal:
        text(d, ((start[0] + end[0]) / 2, start[1] + 0.95), tag, size=9, color=color)
    else:
        text(d, (start[0] + 0.4, (start[1] + end[1]) / 2), tag, size=9, color=color, halign="left")


def draw(wiring, ohms, title, stem):
    d = schemdraw.Drawing(show=False)
    d.config(unit=2.0, fontsize=11, lw=1.3)

    x_last, y_last = X0 + 7 * DX, Y0 - 7 * DY
    bar_y, bar_x = Y0 + 7.0, 0.0
    text(d, (X0 - 6.5, bar_y + 3.0), title, size=20, halign="left")
    text(d, (X0 + 3.5 * DX, bar_y + 1.65), "Pico column pins: drive HIGH, source the current (anodes)", size=12)
    d += elm.Rect(corner1=(X0 - 1.0, bar_y + 0.95), corner2=(x_last + 1.6, bar_y + 0.15), fill="#eeeeee", color=INK)
    d += elm.Rect(corner1=(bar_x - 0.8, Y0 + 1.0), corner2=(bar_x, y_last - 1.0), fill="#eeeeee", color=INK)

    for c, name in enumerate(COLS):
        x = X0 + c * DX
        text(d, (x, bar_y + 0.55), f"GP{macros[name]}", size=10)
        feed(d, (x, bar_y + 0.15), (x, Y0 + 3.3), wiring[name], ohms, horizontal=False)
        d += elm.Line().at((x, Y0 + 3.3)).to((x, y_last - 0.5))
        text(d, (x + 0.55, Y0 + 2.75), name, size=12)
        d += elm.Dot(open=True, radius=0.11).at((x, Y0 + 2.7))

    for r, name in enumerate(ROWS):
        y = Y0 - r * DY
        text(d, (bar_x + 1.05, y + 0.35), f"GP{macros[name]}", size=10)
        feed(d, (bar_x, y), (bar_x + 4.3, y), wiring[name], ohms, horizontal=True)
        d += elm.Line().at((bar_x + 4.3, y)).to((x_last + 2.0, y))
        text(d, (bar_x + 5.0, y + 0.42), name, size=12)
        d += elm.Dot(open=True, radius=0.11).at((bar_x + 5.0, y))

        for c in range(8):
            x = X0 + c * DX
            n = path_count(wiring, r, c)
            top = y + 1.25
            d += elm.Dot(radius=0.07).at((x, top))
            d += elm.Line().at((x, top)).to((x + 0.85, top))
            d += elm.LED().at((x + 0.85, top)).to((x + 0.85, y)).fill(LED_FILL[n]).scale(0.62)
            d += elm.Dot(radius=0.07).at((x + 0.85, y))
            text(d, (x + 1.62, y + 0.62), str(n), size=9, color=LED_FILL[n])

    # Legend, under the grid. The number beside each LED repeats its colour.
    leg_y = y_last - 2.2
    for i, (n, what) in enumerate(((0, "0 resistors: no current limit"),
                                   (1, "1 resistor: correct"),
                                   (2, "2 resistors: dim"))):
        lx = X0 - 6.0 + i * 8.0
        d += elm.Dot(radius=0.2).at((lx, leg_y)).fill(LED_FILL[n]).color(LED_FILL[n])
        text(d, (lx + 0.45, leg_y), what, size=11, halign="left")

    text(d, (bar_x - 1.4, Y0 + 2.2), "Pico row pins: the scan pulls one LOW,\nit sinks the current (cathodes)",
         size=12, halign="left")

    d.draw(show=False)
    d.save(str(OUT / f"{stem}.svg"))
    d.save(str(OUT / f"{stem}.png"), dpi=110)


FIGS = [
    (CURRENT, None, "Current board (as described): resistors only on R pins", "1-current"),
    (OPTION_A, "1 kΩ", "Option A: one resistor on every row (cathode)", "2-option-a"),
    (OPTION_B, "150 Ω", "Option B: one resistor on every column (anode)", "3-option-b"),
]
for fig in FIGS:
    draw(*fig)

CAPTIONS = {
    "1-current": ("Assumes one resistor on each of the 8 R pins and a plain wire on each of the 8 L pins. "
                  "Please check this against your board. The 15 LEDs marked 0 have no current limit."),
    "2-option-a": ("6 edits if the existing R-pin resistors are near 1 kΩ: add 1 kΩ on L3, L5, L6, and replace the resistors on "
                   "R1, R6, R4 with wire. POV scans one column at a time, so each lit LED has its own resistor: about 1.5 mA each, "
                   "whatever else is lit, and up to about 12 mA through the active column pin. Do not fit 150 Ω here: "
                   "a full column would ask one pin for about 80 mA."),
    "3-option-b": ("10 edits: add 150 Ω on L1, L8, L2, L7, L4, and replace the resistors on R8, R7, R3, R2, R5 with wire. "
                   "POV scans one column at a time, so all lit LEDs in that column share one resistor: about 10 mA in total, "
                   "so one lit LED gets about 10 mA and eight get about 1.25 mA each. Static mode scans by row today, which would "
                   "ask a row pin for about 80 mA, so static must move to a column scan before using this value."),
}
sections = ""
for _, _, title, stem in FIGS:
    b64 = base64.b64encode((OUT / f"{stem}.svg").read_bytes()).decode()
    sections += (f"<section><h2>{title}</h2><p>{CAPTIONS[stem]}</p>"
                 f'<img alt="{title}" src="data:image/svg+xml;base64,{b64}"></section>\n')
(OUT / "matrix-wiring.html").write_text(f"""<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><title>Matrix Wiring</title>
<style>body{{font:16px/1.5 system-ui,sans-serif;margin:0 auto;max-width:1100px;padding:16px;background:#fff;color:#222}}
img{{width:100%;height:auto}}section{{margin-bottom:40px;break-inside:avoid}}h2{{margin-bottom:4px}}</style></head><body>
<h1>Matrix wiring comparison</h1>
<p>Current flows from a column pin (driven high), through one LED, into a row pin held low.
POV mode scans one column at a time and static mode currently scans one row at a time; the captions describe POV.
Each LED's colour and number show how many resistors are in its path. Starting values assume a red LED at about 1.8 V from 3.3 V
and ignore the voltage lost in the pin driver, so real currents will be lower.</p>
{sections}</body></html>""")
print("wrote", OUT)
