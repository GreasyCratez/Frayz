#!/usr/bin/env python3
"""Frayz skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

  PEDAL    the satin mint pedal with its unravelling jumper, and our deck: four Q-Link columns and the 16-stitch strip.
  THREADS  our second box: two Q-Link columns.
  BENT     the circuit-bent board (tools/bent_board.py + tools/bent_spec.py), two Q-Link columns.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--scene <dir>] [--page more]
MIT, (c) 2026 GreasyCratez.
"""
import argparse
import json
import math
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, menu_overlay_data, overlay_component)
import bent_board  # noqa: E402
import bent_spec   # noqa: E402
import face3d as F  # noqa: E402
import knit      # noqa: E402
import stomp3d     # noqa: E402
import skin        # noqa: E402

CHASSIS = os.path.join(HERE, "chassis")
CHASSIS_MORE = os.path.join(HERE, "chassis_more")
FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
VALUE_COL = (206, 240, 220)
W, HT, SS = 1280, 628, 4

PARAMS = ["Level", "Rate", "Depth", "Chance", "Smear", "Shape", "Dissolve", "Glitch", "Time", "Filter", "Mix",
          "Engage", "Hold", "Mod Type", "Filter Type", "Sync", "Division", "LFO Div", "Spread", "Seed", "Bars", "Duck",
          "Trails", "Mix Mode", "Drops", "Finger", "Stuck Bit", "Cross", "Moth Holes", "Hum", "Address", "Bend"] \
    + ["Stitch %d" % (i + 1) for i in range(16)]
P = {n: i for i, n in enumerate(PARAMS)}
SHAPES = ["Sine", "Triangle", "Ramp", "Square", "Smooth", "Steps", "Envelope"]
CHOICES = {"Shape": SHAPES, "Mod Type": ["Vibrato", "Tremolo"], "Filter Type": ["Low Pass", "High Pass"],
           "Division": ["Whole", "Dotted", "Triplet", "Half"], "LFO Div": ["x1", "x2", "x3", "x4", "/2", "/4"],
           "Seed": ["Off"] + [str(i) for i in range(1, 17)], "Bars": ["1/2", "1", "2", "4", "8"],
           "Mix Mode": ["Standard", "Split"], "Address": ["STOCK", "XOR", "SHORT"]}
BOOLS = ["Engage", "Hold", "Sync", "Trails", "Bend"]

# Q-Link columns, top to bottom (column A = the most played)
COLUMNS = [["Chance", "Smear", "Glitch", "Dissolve"], ["Time", "Filter", "Mix", "Shape"],
           ["Rate", "Depth", "Mod Type", "Filter Type"], ["Seed", "Bars", "Hold", "Engage"]]
MCOLUMNS = [["Division", "LFO Div", "Spread", "Sync"], ["Duck", "Level", "Mix Mode", "Trails"]]

DEMO = {"Rate": .55, "Depth": .2, "Chance": .66, "Smear": .42, "Shape": 0, "Dissolve": .5, "Glitch": .625, "Time": .62,
        "Filter": .78, "Mix": .48, "Engage": 1, "Hold": 0, "Mod Type": 0, "Filter Type": 0, "Sync": 0, "Division": 0,
        "LFO Div": 0, "Spread": .5, "Seed": 3 / 16, "Bars": .5, "Duck": 0, "Trails": 0, "Mix Mode": 0, "Level": .667}
DEMO_TEXT = {"Rate": "1.39 Hz", "Depth": "20 %", "Chance": "Loop 29 %", "Smear": "42 %", "Shape": "Sine", "Dissolve": "Off",
             "Glitch": "Random 25", "Time": "253 ms", "Filter": "7.6 kHz", "Mix": "48 %", "Level": "+0.0 dB", "Seed": "3",
             "Bars": "2", "Division": "Whole", "LFO Div": "x1", "Spread": "50 %", "Duck": "Off", "Mix Mode": "Standard"}
DEMO_STITCH = [1, 1, 2, 2, 1, 0, 3, 1, 2, 2, 4, 1, 0, 1, 3, 1]
STITCH_FRAMES = 5


def H(name):
    return "Parameter %d" % P[name]


def font(size):
    return ImageFont.truetype(FONT_SEMI, size)


# ------------------------------------------------------------------------------------------------------------------
# The live picture: one knitted stitch per decision. 0 shut, 1 new sound let in, 2 repeated, 3 clock jumped, 4 next one
# ------------------------------------------------------------------------------------------------------------------
def stitch_frames(w, h):
    cols = [(92, 112, 104), (238, 232, 208), (214, 104, 98), (226, 170, 76), None]
    out = []
    for f, col in enumerate(cols):
        im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        if col is None:                                               # the needle's next stitch: an empty loop
            d.arc([w * SS * .2, h * SS * .22, w * SS * .8, h * SS * .78], 0, 360, fill=(226, 236, 224, 255), width=int(2.2 * SS))
            d.line([(w * SS * .12, h * SS * .9), (w * SS * .9, h * SS * .16)], fill=(196, 208, 200, 255), width=int(2.4 * SS))
        else:
            knit._v_stitch(d, w / 2, h / 2 - h * .02, w * .92, h * .78, col, SS)
        out.append(im.resize((w, h), Image.LANCZOS))
    return out


def strip_of(frames):
    w, h = frames[0].size
    s = Image.new("RGBA", (w, h * len(frames)), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        s.paste(f, (0, i * h))
    return s


def stitch_boxes(ch):
    sx, sy, sw, sh = F.STRIP
    out = []
    for i in range(16):
        out.append(ch.rect(sx + 6 + i * (sw - 12) / 16.0 + 1, sy + 5, (sw - 12) / 16.0 - 2, sh - 10))
    w, h = min(b[2] for b in out), min(b[3] for b in out)
    return [[b[0], b[1], w, h] for b in out]


# ------------------------------------------------------------------------------------------------------------------
# Layout table (FLAT page positions; tools/face3d.py builds the 3D scene from it)
# ------------------------------------------------------------------------------------------------------------------
def _knob(p, x, y, ident=None, size=F.DECK_KNOB, wy=None, ww=F.WIN_W, style="deck"):
    w = dict(kind="knob", param=p, cx=x, cy=y, wy=wy, size=size, style=style, ww=ww, wh=F.WIN_H)
    if ident:
        w["id"] = ident
    return w


def _key(p, x, y, off, on, ident=None, lit=(150, 232, 196), w=108, h=46):
    k = dict(kind="button", param=p, cx=x, cy=y, w=w, h=h, sizes=[18.5], text=off, text_on=on, lit=lit, ink=(236, 232, 214),
             ink_on=(8, 24, 20), off="key_%s_off.png" % (ident or p).lower().replace(" ", "_"),
             on="key_%s_on.png" % (ident or p).lower().replace(" ", "_"), pad=10, pad_y=12)
    if ident:
        k["id"] = ident
    return k


def face_widgets():
    wg = []
    for x, p in zip(F.ROW1_X, ("Rate", "Depth", "Chance", "Smear")):
        wg.append(_knob(p, x, F.ROW1_Y, "face " + p, F.KNOB_D, style="pale"))
    for x, p in zip(F.ROW2_X, ("Shape", "Dissolve", "Glitch")):
        wg.append(_knob(p, x, F.ROW2_Y, "face " + p, F.KNOB_D, style="pale"))
    for y, p in zip(F.TRIM_Y, ("Time", "Filter", "Mix")):
        wg.append(_knob(p, F.TRIM_X, y, "face " + p, F.TRIM_D, style="trim"))
    for y, p, ident in zip(F.BTN_Y, ("Mod Type", "Filter Type"), ("face mod", "face cut")):
        wg.append(dict(kind="button", param=p, id=ident, cx=F.BTN_X, cy=y, size=F.BTN_D, text="", lit=(120, 190, 255),
                       ink=(230, 230, 220), ink_on=(10, 10, 20), off="key_%s_off.png" % ident.replace(" ", "_"),
                       on="key_%s_on.png" % ident.replace(" ", "_"), pad=10, pad_y=10, color=(206, 208, 200)))
    for p, (x, y, s_) in (("Hold", F.FOOT_L), ("Engage", F.FOOT_R)):
        wg.append(dict(kind="stomp", param=p, id="foot " + p, cx=x, cy=y, size=s_))
        wg.append(dict(kind="led", param=p, id="lamp " + p, cx=x, cy=F.LED_Y, r=8.5, colors=[(90, 170, 255)], off=(26, 40, 70),
                       strip="led_%s.png" % p.lower(), frames=2))
    for c, names in enumerate(COLUMNS):
        for r, p in enumerate(names):
            x, y = F.COLS[c], F.ROWS[r]
            if p == "Mod Type":
                wg.append(_key(p, x, y, "VIBRATO", "TREMOLO", "deck mod"))
            elif p == "Filter Type":
                wg.append(_key(p, x, y, "LOW PASS", "HIGH PASS", "deck cut"))
            elif p == "Hold":
                wg.append(_key(p, x, y, "HOLD", "HOLDING", "deck hold", lit=(228, 176, 90)))
            elif p == "Engage":
                wg.append(_key(p, x, y, "BYPASSED", "ENGAGED", "deck engage", w=120))
            else:
                wg.append(_knob(p, x, y, "deck " + p, wy=y + F.WIN_DY))
    return wg


def more_widgets():
    wg = []
    for c, names in enumerate(MCOLUMNS):
        for r, p in enumerate(names):
            x, y = F.MCOLS[c], F.MROWS[r]
            if p == "Sync":
                wg.append(_key(p, x, y, "FREE TIME", "SYNCED", w=130))
            elif p == "Trails":
                wg.append(_key(p, x, y, "TRAILS OFF", "TRAILS ON", w=130))
            elif p == "Mix Mode":
                wg.append(_key(p, x, y, "STANDARD", "SPLIT", w=130))
            else:
                wg.append(_knob(p, x, y, size=58, wy=y + F.MWIN_DY, ww=110))
    return wg


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
R = "%d %d %d %d"
BGC = "ff121214"


def film_image(image, frames):
    return obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", image), ("numFrames", frames), ("handleName", "Data"))


def column_rect(widgets, params, pad=3):
    """A Q-Link frame round one column."""
    b = [w.get("cell") or w["box"] for w in widgets if w["param"] in params]
    x0, y0 = min(v[0] for v in b) - pad, min(v[1] for v in b) - 3
    x1, y1 = max(v[0] + v[2] for v in b) + pad, max(v[1] + v[3] for v in b) + 3
    return "%d %d %d %d" % (x0, y0, x1 - x0, y1 - y0)


def order(wg):
    return sorted(wg, key=lambda w: {"led": 0, "knob": 1, "stomp": 3, "button": 4}[w["kind"]])


CH = {}


def build_tui(face, more, stitches, defs):
    defs = list(defs.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), BGC)))
    defs.append(("menu overlay", overlay_component("MenuOverlay", menu_overlay_data(), BGC)))

    children = [entry("stitch %d" % (i + 1), "Image", film_image("stitch.png", STITCH_FRAMES), R % tuple(b), "No", "Hide", "Always",
                      remap=[("Data", H("Stitch %d" % (i + 1)))]) for i, b in enumerate(stitches)]
    for w in order(face):
        children.append(skin.entry_for(w, H, [("Data", H(w["param"]))]))
    mchildren = [skin.entry_for(w, H, [("Data", H(w["param"]))]) for w in order(more)]

    deck = [w for w in face if w["cx"] > F.DECK[0]]
    rects = [skin.qrect(deck, c, pad=5, ch=CH["pedal"]) for c in COLUMNS]
    mrects = [skin.qrect(more, c, pad=8, ch=CH["more"]) for c in MCOLUMNS]
    tabs = [obj(("version", 1), ("tabName", "PEDAL"), ("fnKeyIndex", 0), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], children, BGC, bg_image="bg_pedal.png")),
                ("qlinkBoundsData", rects)),
            obj(("version", 1), ("tabName", "THREADS"), ("fnKeyIndex", 1), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], mchildren, BGC, bg_image="bg_more.png")),
                ("qlinkBoundsData", mrects))]
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 2), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, BGC, bg_image="bg_bent.png")),
                    ("qlinkBoundsData", brects)))
    replacements = [obj(("key", H(n)), ("value", list(c))) for n, c in CHOICES.items()]
    replacements += [obj(("key", H(n)), ("value", ["Off", "On"])) for n in BOOLS]
    seen, uniq = set(), []
    for k, v in defs:
        if k not in seen:
            seen.add(k)
            uniq.append((k, v))
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in uniq]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page)), rects, mrects


def build_qlinks():
    def qmap(cols):
        m = {}
        for c, params in enumerate(cols):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    pages = [COLUMNS, MCOLUMNS, bent_spec.qlink_columns(bent_spec.SPEC)]
    entries = [obj(("Tab", i + 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(c))) for i, c in enumerate(pages)]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", qmap(COLUMNS)))


# ------------------------------------------------------------------------------------------------------------------
def render_preview(bg, wg, assets, boxes=(), qrects=(), demo=None, stitches=DEMO_STITCH):
    norm = lambda p: float((demo or {}).get(p, DEMO.get(p, 0)))  # noqa: E731
    im = bg.convert("RGBA")
    for i, box in enumerate(boxes):
        im.alpha_composite(stomp3d.frame(assets["stitch.png"], stitches[i], STITCH_FRAMES), tuple(box[:2]))
    for w in order(wg):
        skin.preview(im, w, assets, norm, DEMO_TEXT.get(w["param"], ""), font(21), VALUE_COL)
    d = ImageDraw.Draw(im)
    for q in qrects:
        x, y, w_, h = map(int, q.split())
        d.rounded_rectangle([x, y, x + w_, y + h], radius=10, outline=(255, 190, 70, 255), width=3)
    return im


def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        sys.exit("make_skin: the plugin's parameters are %s, the skin expects %s" % (names, PARAMS))
    for p in params:
        if p["name"] in CHOICES and p.get("choices") and p["choices"] != CHOICES[p["name"]]:
            sys.exit("make_skin: choices of %s differ: %s" % (p["name"], p["choices"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene", help="only write the 3D scene for tools/stomp3d/bake.py into this folder")
    ap.add_argument("--page", default="", help="which scene: '' (PEDAL) or more")
    a = ap.parse_args()
    check_params(a.params)
    if a.scene:
        (F.build_more(more_widgets()) if a.page == "more" else F.build(face_widgets())).export(a.scene)
        return
    ch, mch = stomp3d.Chassis(CHASSIS), stomp3d.Chassis(CHASSIS_MORE)
    face = skin.place(ch, face_widgets())
    more = skin.place(mch, more_widgets())
    stitches = stitch_boxes(ch)
    CH.update(pedal=ch, more=mch)
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    dark = dict(color=(22, 34, 30), width=4.6, edge=(255, 255, 255, 140))
    light = dict(color=(224, 238, 226), width=4.2, edge=(0, 0, 0, 200))
    skin.save_parts(ch, face, save, {"deck": dark, "pale": dict(color=(30, 52, 44), width=5.0, edge=(255, 255, 255, 120)),
                                     "trim": light}, FONT_SEMI)
    for w in more:
        if w["kind"] == "knob":
            w["strip"] = "ptr_more_%d.png" % w["size"]
    skin.save_parts(mch, more, save, {"deck": dark}, FONT_SEMI)
    save("stitch.png", strip_of(stitch_frames(*stitches[0][2:])))
    bg, mbg = ch.background(), mch.background()
    bg.convert("RGB").save(os.path.join(a.out, "bg_pedal.png"), optimize=True)
    mbg.convert("RGB").save(os.path.join(a.out, "bg_more.png"), optimize=True)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    defs = dict(skin.defs(face, VALUE_COL, height=26.0))
    defs.update(skin.defs(more, VALUE_COL, height=26.0))
    tui, rects, mrects = build_tui(face, more, stitches, defs)
    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(tui) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")

    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        render_preview(bg, face, assets, stitches).convert("RGB").save(os.path.join(a.preview, "Frayz - PEDAL (clean).png"))
        render_preview(bg, face, assets, stitches, rects).convert("RGB").save(os.path.join(a.preview, "Frayz - PEDAL.png"))
        other = {"Hold": 1, "Mod Type": 1, "Filter Type": 1, "Engage": 0, "Chance": .05, "Smear": 1.0, "Glitch": 0.0, "Dissolve": 1.0}
        render_preview(bg, face, assets, stitches, rects, other).convert("RGB").save(os.path.join(a.preview, "Frayz - PEDAL (other).png"))
        render_preview(mbg, more, assets, (), mrects, {"Sync": 1, "Trails": 1, "Mix Mode": 1}).convert("RGB").save(
            os.path.join(a.preview, "Frayz - THREADS.png"))
        bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO).convert("RGB").save(
            os.path.join(a.preview, "Frayz - BENT.png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
