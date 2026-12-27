"""Frayz's pages as stomp3d scenes: the satin mint pedal with its unravelling jumper and our darker deck (PEDAL), and our
second box (THREADS), on the butcher-block desk, in the flat page's own positions. make_skin.py --scene exports a page,
tools/stomp3d/bake.py bakes it into tools/chassis/ (tools/chassis_more/).
MIT, (c) 2026 GreasyCratez.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import gc_mark  # noqa: E402
import skin  # noqa: E402
import knit  # noqa: E402

SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
K = stomp3d.K

PEDAL = (20, 14, 548, 600)
DECK = (590, 16, 668, 596)
PMID = PEDAL[0] + PEDAL[2] / 2            # 294

# the pedal face: the real box's knob places
ROW1_Y, ROW2_Y, KNOB_D = 80, 198, 76
ROW1_X = (90, 226, 362, 498)              # Rate Depth Chance Smear
ROW2_X = (158, 294, 430)                  # Shape Dissolve Glitch
TRIM_X, TRIM_Y, TRIM_D = 521, (296, 374, 452), 48     # Time Filter Mix
BTN_X, BTN_Y = 462, (296, 374)            # Vibrato/Tremolo, Low/High
BTN_D = 40
ART = (34, 262, 408, 230)                 # the jumper
FOOT_L, FOOT_R = (90, 538, 60), (498, 538, 60)
LED_Y = 494
WORD = (PMID, 530, 190)
MARK = (PMID, 580, 92)

# the deck
COLS = (676, 840, 1004, 1168)
ROWS = (106, 218, 330, 442)
DECK_KNOB, NAME_DY, WIN_DY, WIN_W, WIN_H = 52, 37, 62, 116, 26
STRIP = (624, 555, 600, 45)               # the 16 stitches

MORE = (40, 16, 1200, 600)
MCOLS = (176, 372)
MROWS = (112, 232, 352, 472)
MWIN_DY = 68
MART = (500, 118, 700, 320)

MINT = (148, 200, 170)
DMINT = (44, 78, 68)
INK = (18, 34, 30)
CREAM = (238, 234, 216)


def styles():
    return {"pale": dict(shape="dome", height=.30, skirt=(196, 214, 196), cap_color=(232, 236, 214), cap=.80, flutes=30),
            "trim": dict(shape="dome", height=.17, skirt=(24, 30, 30), cap_color=(44, 52, 52), cap=.84, flutes=24),
            "deck": dict(shape="spun", height=.27, skirt=(20, 30, 28), cap_color=(232, 236, 214), cap_metal=.6, flutes=48, cuts=6)}


def build(widgets):
    px, py, pw, ph = PEDAL
    sc = stomp3d.Scene(
        slabs=[dict(id="pedal", rect=list(PEDAL), height=.92, radius=30, color=MINT, finish="satin", bevel=.11,
                    screws=[[px + 16, py + 16], [px + pw - 16, py + 16], [px + 16, py + ph - 16], [px + pw - 16, py + ph - 16]],
                    jacks=[[-1, 150], [-1, 236], [1, 150], [1, 236]]),
               dict(id="deck", rect=list(DECK), height=.40, radius=22, color=DMINT, finish="satin", bevel=.08)],
        styles=styles())
    pr = sc.print
    d = pr.d

    # ---- the face's art -------------------------------------------------------------------------------------------------
    ax, ay, aw, ah = ART
    art = knit.picture(aw, ah, K, stitch=9.0)
    pr.paste(art, ax, ay)

    def label(x, y, s, size=20):
        pr.text((x, y), s, SEMI, size, INK, track=1.6, bold=.35)

    for x, n in zip(ROW1_X, ("RATE", "DEPTH", "CHANCE", "SMEAR")):
        label(x, ROW1_Y + 52, n)
    for x, n in zip(ROW2_X, ("SHAPE", "DISSOLVE", "GLITCH")):
        label(x, ROW2_Y + 52, n)
    for y, n in zip(TRIM_Y, ("TIME", "FILTER", "MIX")):
        label(TRIM_X, y - 34, n, 18.5)
    label(BTN_X, BTN_Y[0] + 32, "TREM", 18)
    label(BTN_X, BTN_Y[1] + 32, "HIGH", 18)
    label(FOOT_L[0], FOOT_L[1] + 45, "HOLD", 19)
    label(FOOT_R[0], FOOT_R[1] + 45, "ON / OFF", 19)

    wm, wh = knit.wordmark(WORD[2], K)
    pr.paste(wm, WORD[0] - wm.width / K / 2, WORD[1] - wm.height / K / 2)
    pr.note("Frayz wordmark", (WORD[0] - wm.width / K / 2 + 16, WORD[1] - wm.height / K / 2 + 8,
                               WORD[0] + wm.width / K / 2 - 16, WORD[1] + wm.height / K / 2 - 8), None, INK, wide=True)
    pr.mark(gc_mark, MARK[0], MARK[1], MARK[2], INK)

    # ---- our deck -------------------------------------------------------------------------------------------------------
    dx0, dy0, dw, dh = DECK
    d.rounded_rectangle([dx0 + 10, dy0 + 10, dx0 + dw - 10, dy0 + dh - 10], radius=14, outline=(126, 162, 140, 255), width=1.2)
    for c_, t in enumerate(("CHANCE", "TONE", "WOBBLE", "PATTERN")):
        pr.text((COLS[c_], 46), t, SEMI, 21, (178, 222, 196), track=3.4, bold=.3)
        d.line([(COLS[c_] - 62, 66), (COLS[c_] + 62, 66)], fill=(126, 162, 140, 255), width=1.6)
    for c_, names in enumerate((("CHANCE", "SMEAR", "GLITCH", "DISSOLVE"), ("TIME", "FILTER", "MIX", "SHAPE"),
                                ("RATE", "DEPTH", "", ""), ("SEED", "BARS", "", ""))):
        for r, t in enumerate(names):
            if t:                                  # a key says what it is on its cap
                pr.text((COLS[c_], ROWS[r] + NAME_DY), t, SEMI, 18.5, CREAM, track=1.3)
    sx, sy, sw, sh = STRIP
    sc.screen(sx + sw / 2, sy + sh / 2, sw, sh, (20, 32, 30), bezel=5, height=.04, metal=.4, rough=.45, radius=8)
    ly = sy - 17
    pr.text((sx + 4, ly), "LAST 16 TURNS", SEMI, 18, CREAM, track=2, anchor="lm")
    x = sx + 176
    for t, col in (("IN", CREAM), ("AGAIN", (248, 156, 144)), ("JUMP", (232, 184, 90)), ("SHUT", (164, 186, 174))):
        d.ellipse([x, ly - 6, x + 12, ly + 6], fill=col)
        pr.text((x + 18, ly), t, SEMI, 18, col, track=1.4, anchor="lm")
        x += 26 + stomp3d.text_width(SEMI, 18, t, 1.4) + 26

    skin.scene(sc, widgets, SEMI, window=(14, 26, 24), rim=(120, 150, 134), key=(34, 58, 52))
    return sc


def build_more(widgets):
    sc = stomp3d.Scene(slabs=[dict(id="more", rect=list(MORE), height=.42, radius=30, color=DMINT, finish="satin", bevel=.09,
                                   screws=[[70, 46], [1210, 46], [70, 586], [1210, 586]])],
                       styles=styles())
    pr = sc.print
    d = pr.d
    x0, y0, w, h = MORE
    d.rounded_rectangle([x0 + 14, y0 + 14, x0 + w - 14, y0 + h - 14], radius=20, outline=(126, 162, 140, 255), width=1.4)
    for c_, t in enumerate(("THE PATTERN", "THE ROOM")):
        pr.text((MCOLS[c_], 50), t, SEMI, 21, (178, 222, 196), track=3.2, bold=.3)
    d.line([(478, 56), (478, 580)], fill=(110, 146, 126), width=1.4)
    for c_, names in enumerate((("DIVISION", "LFO SPEED", "SPREAD", ""), ("DUCK", "LEVEL", "", ""))):
        for r, t in enumerate(names):
            if t:
                pr.text((MCOLS[c_], MROWS[r] + 42), t, SEMI, 19, CREAM, track=1.4)
    ax, ay, aw, ah = MART
    sc.screen(ax + aw / 2, ay + ah / 2, aw, ah, MINT, bezel=8, height=.05, metal=.5, rough=.4, radius=12)
    art = knit.picture(aw - 24, ah - 20, K, seed=23, stitch=13.0, grow=1.35)
    pr.paste(art, ax + 12, ay + 10)
    wm, wh = knit.wordmark(200, K, col=(236, 232, 214))
    pr.paste(wm, 850 - wm.width / K / 2, 68 - wm.height / K / 2)
    pr.note("Frayz wordmark", (750, 56, 950, 90), None, CREAM, wide=True)
    pr.text((850, 462), "SEED rolls the same dice every BARS, so a glitch comes back on the beat.", SEMI, 20, CREAM, track=.6)
    pr.text((850, 492), "Seed Off: new every time.  Sync: Rate and Time step in note values.", SEMI, 19, CREAM, track=.5)
    pr.text((850, 522), "Mix Mode Split: Mix left = wobble only, middle = all, right = repeats only.", SEMI, 19, CREAM, track=.3)
    pr.mark(gc_mark, 1150, 560, 92, CREAM)
    skin.scene(sc, widgets, SEMI, window=(14, 26, 24), rim=(120, 150, 134), key=(34, 58, 52))
    return sc
