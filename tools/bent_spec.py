"""bent_spec.py - Frayz's BENT page: what goes on the mint board (drawn by tools/bent_board.py, the family's shared
board; this file only says what is on this plugin's board).

The board is the delay's workings: two memory chips, a clock crystal, the input gate. The bends:
  DROPS        a cold joint on the write line       -> stitches go missing at random
  FINGER       a finger on the clock                -> the pitch bends with how hard you play
  STUCK BIT    a data line tied high                -> crunchy, stepped repeats
  CROSS        output wired back into the other side -> repeats swap sides and pile up
  MOTH HOLES   address lines that lose their place  -> the read head skips about
  HUM          a clip lead to the transformer       -> 100 Hz wobble on the clock
  ADDRESS      STOCK / XOR / SHORT                  -> scrambled order, or a tiny memory (comb and buzz)
  BEND         the toggle that switches all of it in (down = the stock pedal)
Mint solder mask, a moth in the copper, REV GC-139.

Q-Links in COLUMNS: the shared bent_board.py draws two rows of four panels, so this file registers a two-column layout at
run time (as other plugins of the family do); bent_board.py stays byte-identical.
MIT, (c) 2026 GreasyCratez.
"""
import math

from PIL import Image, ImageDraw

import bent_board as bb

# ---- mint mask and moth mascot, registered at run time ----------------------------------------------------------
bb.MASKS["mint"] = dict(sub=(22, 70, 56), pour=(56, 124, 98), hi=(68, 140, 112), hi2=(100, 172, 140), hatch=(96, 166, 134),
                        panel=(12, 36, 30), line=(226, 248, 236), dim=(196, 232, 214), edge=(10, 34, 28), bevel=(92, 160, 128))

_mascot = bb.mascot_mask


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "moth":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    at = lambda px, py: (bb.P(x + px * s), bb.P(y + py * s))  # noqa: E731
    poly = lambda pts, fill=255: d.polygon([at(*p) for p in pts], fill=fill)  # noqa: E731
    ell = lambda cx, cy, rx, ry, fill=255: d.ellipse([at(cx - rx, cy - ry), at(cx + rx, cy + ry)], fill=fill)  # noqa: E731
    for f in (-1, 1):
        o = lambda px, py: (100 + f * px, py)  # noqa: E731
        poly([o(8, 74), o(46, 26), o(108, 24), o(118, 54), o(96, 96), o(52, 108), o(10, 104)])
        poly([o(8, 106), o(56, 108), o(84, 140), o(66, 182), o(34, 190), o(16, 156)])
        ell(100 + f * 72, 58, 16, 16, 0)
        ell(100 + f * 72, 58, 7, 7)
        ell(100 + f * 50, 148, 10, 10, 0)
        d.line([at(100 + f * 6, 62), at(100 + f * 30, 16), at(100 + f * 46, 8)], fill=255, width=bb.PW(3 * s))
    ell(100, 72, 11, 12)
    ell(100, 130, 12, 62)
    return m, [], []


bb.mascot_mask = _mascot_mask

# ---- the two-column layout --------------------------------------------------------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    """row 0 = the left column (spec "top"), row 1 = the right column (spec "bottom"); col = place, top to bottom."""
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


_layout = bb.control_layout


def _control_layout(ctl, row, col):
    out = _layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":                                  # the shared board's 40 px segments: finger size
            wd.update(y=wd["y"] - 4, h=48)
    return out


bb.control_layout = _control_layout
bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts ----------------------------------------------------------------------------------------------------
CHIPS = ((540, 200), (740, 200))


def parts(d, lyr):
    _ = lyr
    for (x, y), t in zip(CHIPS, ("RAM L", "RAM R")):
        bb.dip(d, x, y, 16, 108, 48, (t, "64K x 16"))
    bb.crystal(d, 640, 332, "32.768")
    for k, t in enumerate(("47n", "22n", "4n7", "1n")):
        x = 428 + k * 74
        bb.film_box(d, x, 410, 50, 22, t)
        bb.silk_text(d, (x - 12, 430), "C%d" % (k + 1), 13)
    bb.electrolytic(d, 878, 196, 17, "C9 25u")
    bb.resistor(d, 800, 904, 270)
    bb.silk_text(d, (824, 284), "R6 4k7", 13)
    bb.pot(d, 420, 524, 24, "CLOCK")
    bb.ldr(d, 420, 200, 15)
    bb.silk_text(d, (400, 222), "GATE", 13)


SPEC = dict(
    mask="mint",
    title="FRAYZ",
    rev="REV GC-139",
    mascot=("moth", 540, 130, 0.9),
    seed=139,
    top=[
        dict(kind="knob", param="Drops", name="Drops", pad_dx=LPAD, to=(420, 200),
             path=[lpad(0), (380, lpad(0)[1]), (396, 190), (420, 200)]),
        dict(kind="knob", param="Finger", name="Finger", pad_dx=LPAD, to=(610, 332),
             path=[lpad(1), (380, lpad(1)[1]), (396, 316), (470, 316), (500, 346), (600, 346), (610, 332)]),
        dict(kind="knob", param="Stuck Bit", name="Stuck Bit", pad_dx=LPAD, to=(CHIPS[0][0], CHIPS[0][1] + 40),
             path=bb.route_hv(lpad(2), (384, 390))),
        dict(kind="knob", param="Cross", name="Cross", pad_dx=LPAD, to=(420, 500),
             path=[lpad(3), (370, lpad(3)[1]), (386, lpad(3)[1] - 16), (386, 470)]),
    ],
    bottom=[
        dict(kind="knob", param="Moth Holes", name="Moth Holes", pad_dx=RPAD, to=(CHIPS[1][0] + 40, CHIPS[1][1] - 30),
             path=[rpad(0), (930, rpad(0)[1]), (914, 46), (790, 46), (774, 62), (774, 166)]),
        dict(kind="knob", param="Hum", name="Hum", pad_dx=RPAD, to=(904, 270),
             path=[rpad(1), (930, rpad(1)[1]), (918, 184), (918, 270), (904, 270)]),
        dict(kind="seg", param="Address", name="Address", options=["STOCK", "XOR", "SHORT"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(CHIPS[0][0] + 40, CHIPS[0][1] + 40), (640, 300), (640, 320)],
        [(CHIPS[1][0] - 40, CHIPS[1][1] + 40), (660, 280), (660, 320)],
        [(420, 215), (420, 352), (436, 368), (520, 368)],
        [(442, 520), (480, 520), (496, 540)],
        [(764, 300), (780, 290), (794, 270), (800, 270)],
    ],
    parts=parts,
    tape=[(748, 298, 56, 20, -22, 5), (540, 164, 42, 13, 70, 6)],
    wires=[
        ((436, 140), (470, 96), (660, 90), (CHIPS[1][0] - 30, CHIPS[1][1] - 34), (236, 236, 236)),
        ((675, 410), (690, 490), (300, 480), (420, 312), (240, 200, 40)),
        ((861, 199), (806, 232), (800, 340), (CHIPS[1][0] + 40, CHIPS[1][1] + 36), (230, 90, 90)),
    ],
    leads=[((386, 470), (CHIPS[0][0] - 56, CHIPS[0][1] + 20), 250, 80, (220, 40, 40), 60)],
    glue=[(CHIPS[0][0] - 50, CHIPS[0][1] + 34, 17, 12)],
    kapton=[(746, 262, 30, 14, 16, 21)],
    sticker=(604, 488),
    notes=[
        (470, 84, "dropped one", 19, -3),
        (700, 96, "moths!", 19, 4),
        (432, 268, "poke it", 19, -4),
        (436, 447, "crossed yarn", 19, 2),
        (672, 444, "hum along", 20, -5),
        (842, 316, "lose your place", 17, 4),
        (850, 430, "bzzz", 19, -6),
    ],
    arrows=[],
    skulls=[(350, 60, 10)],
    stars=[(930, 340), (352, 600), (920, 600)],
    tag=(828, 476),
    legend=(560, 548),
)

PRODUCT = "Frayz"
TABS = ["PEDAL", "THREADS", "BENT"]
ACTIVE = 2
DEMO = {"Drops": (0.3, "30 %"), "Finger": (0.55, "55 %"), "Stuck Bit": (0.4, "40 %"), "Cross": (0.25, "25 %"),
        "Moth Holes": (0.0, "Off"), "Hum": (0.45, "45 %"), "Address": (1, ""), "Bend": (1, "")}
