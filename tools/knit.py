"""knit.py - Frayz's own art, drawn by code: a hand-knitted sweater whose right side unravels into yarn, birds and moths,
and the stitched FRAYZ lettering. Everything is a fixed seed, so every build draws the same picture.
MIT, (c) 2026 GreasyCratez.
"""
import math
import random

from PIL import Image, ImageChops, ImageDraw, ImageFilter

INK = (20, 36, 32)
CREAM = (240, 232, 208)
ROSE = (190, 98, 92)
TEAL = (52, 112, 116)
MUSTARD = (206, 156, 66)
PLUM = (112, 82, 110)

# fair-isle chart, one character per stitch: c cream, r rose, t teal, m mustard, p plum. Read row by row, repeats.
CHART = [
    "cccccccccccc", "cccccccccccc", "rrrrrrrrrrrr", "cccccccccccc", "ctcccccctccc", "tttcccctttcc", "ctcccccctccc",
    "cccccccccccc", "mmcmmcmmcmmc", "cccccccccccc", "tttttttttttt", "tctttctttctt", "tttttttttttt", "cccccccccccc",
    "ccrcccccrccc", "crrrcccrrrcc", "ccrcccccrccc", "cccccccccccc", "pppppppppppp", "cccccccccccc", "mcmcmcmcmcmc",
    "cccccccccccc", "rrrrrrrrrrrr", "rrrrrrrrrrrr"]
COL = dict(c=CREAM, r=ROSE, t=TEAL, m=MUSTARD, p=PLUM)


def _sweater_mask(w, h, k):
    """The garment in an L mask: a crew-neck jumper with both sleeves, in a w x h box, drawn at k x."""
    m = Image.new("L", (int(w * k), int(h * k)), 0)
    d = ImageDraw.Draw(m)
    P = lambda *pts: [(x * w * k, y * h * k) for x, y in pts]  # noqa: E731
    d.polygon(P((.34, .055), (.40, .02), (.60, .02), (.66, .055), (.98, .20), (.99, .62), (.84, .65), (.77, .34),
                (.77, .995), (.23, .995), (.23, .34), (.16, .65), (.01, .62), (.02, .20)), fill=255)
    d.ellipse([(.39 * w) * k, (-.085 * h) * k, (.61 * w) * k, (.135 * h) * k], fill=0)
    return m


def _v_stitch(d, x, y, sw, sh, col, k, ang=0.0, lean=0.0):
    """One knit stitch: two slanted loops meeting at the bottom, outlined in ink."""
    for side in (-1, 1):
        cx = x + side * sw * .24
        pts = []
        for i in range(14):
            a = math.tau * i / 14
            px, py = math.cos(a) * sw * .25, math.sin(a) * sh * .58
            r = side * (-.55) + lean
            qx, qy = px * math.cos(r) - py * math.sin(r), px * math.sin(r) + py * math.cos(r)
            if ang:
                ox, oy = cx - x + qx, qy
                qx, qy = ox * math.cos(ang) - oy * math.sin(ang) - (cx - x), ox * math.sin(ang) + oy * math.cos(ang)
            pts.append(((cx + qx) * k, (y + qy) * k))
        d.polygon(pts, fill=col, outline=tuple(int(c * .52) for c in col), width=max(1, int(k * .6)))


def bird(d, x, y, s, col, k, flip=1, flap=0.0):
    """A small swallow: two swept, curved wings, round head, deeply forked tail."""
    P = lambda pts: [((x + px * s * flip) * k, (y + py * s) * k) for px, py in pts]  # noqa: E731
    def curve(*c):
        return _bez(*c, n=14)
    far = curve((.18, -.05), (.1, -.7 - flap), (-.35, -1.05 - flap), (-1.0, -1.1 - flap)) \
        + curve((-1.0, -1.1 - flap), (-.55, -.75 - flap), (-.4, -.4), (-.28, .02))
    body = curve((.95, -.14), (.62, -.5), (.2, -.3), (-.2, -.16)) + [(-1.55, .02), (-.82, .14), (-1.4, .62), (-.45, .3)] \
        + curve((-.45, .3), (0, .48), (.55, .24), (.72, .02)) + [(.95, -.14)]
    near = curve((.42, .04), (.35, -.45 - flap), (.0, -.6 - flap), (-.55, -.45 - flap)) \
        + curve((-.55, -.45 - flap), (-.2, -.25), (-.15, 0), (-.08, .2))
    dk = tuple(int(c * .8) for c in col)
    for poly, fill in ((far, dk), (body, col), (near, col)):
        d.polygon(P(poly), fill=fill, outline=INK, width=max(1, int(k * 1.1)))
    d.polygon(P(curve((.72, .02), (.55, .2), (.1, .38), (-.4, .26)) + [(.0, .2)]), fill=CREAM)
    ex, ey = P([(.56, -.17)])[0]
    d.ellipse([ex - k * 1.3, ey - k * 1.3, ex + k * 1.3, ey + k * 1.3], fill=INK)
    d.polygon(P([(.93, -.2), (1.22, -.1), (.93, -.06)]), fill=INK)


def moth(d, x, y, s, col, k, tilt=0.0):
    ca, sa = math.cos(tilt), math.sin(tilt)
    P = lambda pts: [((x + (px * ca - py * sa) * s) * k, (y + (px * sa + py * ca) * s) * k) for px, py in pts]  # noqa: E731
    for f in (-1, 1):
        upper = [(.08 * f, -.1), (.55 * f, -.75), (1.05 * f, -.66), (.98 * f, -.14), (.55 * f, .08), (.1 * f, .08)]
        lower = [(.08 * f, .05), (.55 * f, .12), (.78 * f, .46), (.48 * f, .72), (.2 * f, .5)]
        d.polygon(P(upper), fill=col, outline=INK, width=max(1, int(k * 1.1)))
        d.polygon(P(lower), fill=tuple(int(c * .82) for c in col), outline=INK, width=max(1, int(k * 1.1)))
        for (sx, sy, r) in ((.66 * f, -.40, .14), (.48 * f, .35, .09)):
            cx, cy = P([(sx, sy)])[0]
            d.ellipse([cx - r * s * k, cy - r * s * k, cx + r * s * k, cy + r * s * k], fill=CREAM, outline=INK,
                      width=max(1, int(k * .8)))
        d.line(P([(.05 * f, -.3), (.26 * f, -.68), (.42 * f, -.78)]), fill=INK, width=max(1, int(k * 1.1)))
    body = [(0, -.36), (.1, -.22), (.12, .12), (.05, .52), (0, .6), (-.05, .52), (-.12, .12), (-.1, -.22)]
    d.polygon(P(body), fill=INK)


def _bez(p0, p1, p2, p3, n=44):
    out = []
    for i in range(n + 1):
        t = i / n
        u = 1 - t
        out.append(tuple(u ** 3 * p0[j] + 3 * u * u * t * p1[j] + 3 * u * t * t * p2[j] + t ** 3 * p3[j] for j in (0, 1)))
    return out


def yarn(d, pts, col, k, w=2.6, wob=1.6, ph=0.0):
    """A loose strand: wavy, inked round the edge, with a light twist."""
    out = []
    for i, (x, y) in enumerate(pts):
        j = min(len(pts) - 1, i + 1)
        a = math.atan2(pts[j][1] - pts[max(0, i - 1)][1], pts[j][0] - pts[max(0, i - 1)][0])
        s = math.sin(i * .9 + ph) * wob * min(1.0, i / 8)
        out.append(((x - math.sin(a) * s) * k, (y + math.cos(a) * s) * k))
    if sum(col[:3]) > 600:
        col = (226, 212, 176)                      # oatmeal, so loose cream yarn still reads on the mint
    d.line(out, fill=INK, width=int((w + 2.2) * k), joint="curve")
    d.line(out, fill=col, width=int(w * k), joint="curve")
    for i in range(2, len(out) - 2, 3):
        x, y = out[i]
        d.line([(x - k * .9, y - k * .9), (x + k * .9, y + k * .9)], fill=tuple(int(c * .7) for c in col), width=max(1, int(k * .7)))


def picture(w, h, k=4, seed=11, stitch=9.0, grow=1.0):
    """RGBA of k x (w, h): the sweater fraying. w, h in flat page pixels. grow = size of birds, moths and yarn."""
    rng = random.Random(seed)
    im = Image.new("RGBA", (int(w * k), int(h * k)), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    sw_w, sw_h = w * .66, h * .97
    ox, oy = w * .005, h * .02
    mask = _sweater_mask(sw_w, sw_h, k)
    mp = mask.load()

    def inside(x, y):
        a, b = int((x - ox) * k), int((y - oy) * k)
        return 0 <= a < mask.width and 0 <= b < mask.height and mp[a, b] > 128

    sh = stitch * .92
    cols = int(sw_w / stitch) + 2
    rows = int(sw_h / sh) + 2

    def fray(row):                                             # where the knit stops, as a fraction of the sweater
        t = row / max(1, rows - 1)
        return .60 + .12 * math.sin(t * 9.0 + 1.0) * .5 + .08 * math.sin(t * 23.0) * .5 - .14 * max(0.0, t - .55) \
            + .10 * max(0.0, .2 - t)

    # a dark ground under the intact knit only, so the gaps between stitches read as ink
    ground = Image.new("L", mask.size, 0)
    gd = ImageDraw.Draw(ground)
    for r in range(rows):
        y = oy + (r + .5) * sh
        xr = ox + sw_w * fray(r)
        for c in range(cols):
            x = ox + (c + .5) * stitch
            if x < xr - stitch * 3.2 and inside(x, y):
                gd.ellipse([(x - ox - stitch * .75) * k, (y - oy - sh * .75) * k, (x - ox + stitch * .75) * k, (y - oy + sh * .75) * k], fill=255)
    ground = ImageChops.multiply(ground, mask)
    lay = Image.new("RGBA", mask.size, (60, 62, 52, 255))
    lay.putalpha(ground)
    im.alpha_composite(lay, (int(ox * k), int(oy * k)))
    d = ImageDraw.Draw(im)

    ends = []
    for r in range(rows):
        y = oy + (r + .5) * sh
        xr = ox + sw_w * fray(r)
        last = None
        for c in range(cols):
            x = ox + (c + .5) * stitch
            if not inside(x, y):
                continue
            ch = CHART[r % len(CHART)][c % 12]
            col = COL[ch]
            over = (x - (xr - stitch * 4)) / (stitch * 4)
            if x > xr:
                break
            jx = jy = ang = 0.0
            if over > 0:                                       # the last stitches work loose
                jx, jy = rng.uniform(-1.5, 3.5) * over, rng.uniform(-3.2, 3.2) * over
                ang = rng.uniform(-.7, .7) * over
                if rng.random() < .28 * over:
                    continue
            _v_stitch(d, x + jx, y + jy, stitch * 1.08, sh * 1.12, col, k, ang)
            last = (x + jx, y + jy, col)
        if last and r % 1 == 0:
            ends.append((r, last))

    # ribbed hem and cuffs: fine upright ribs
    for x0, x1, y0, y1 in ((.23, .58, .90, .995), (.015, .15, .545, .63)):
        n = int((x1 - x0) * sw_w / 6)
        for i in range(n):
            x = ox + sw_w * (x0 + (x1 - x0) * (i + .5) / n)
            yy0, yy1 = oy + sw_h * y0, oy + sw_h * y1
            if inside(x, (yy0 + yy1) / 2):
                d.line([(x * k, yy0 * k), (x * k, yy1 * k)], fill=INK + (220,), width=int(1.4 * k))

    # the outline of the intact side and the collar
    edge = mask.filter(ImageFilter.MaxFilter(int(k * 2) * 2 + 1))
    edge = ImageChops.subtract(edge, mask)
    keep = Image.new("L", mask.size, 0)
    ImageDraw.Draw(keep).rectangle([0, 0, sw_w * .60 * k, sw_h * k], fill=255)
    edge = ImageChops.multiply(edge, keep)
    lay = Image.new("RGBA", mask.size, INK + (255,))
    lay.putalpha(edge)
    im.alpha_composite(lay, (int(ox * k), int(oy * k)))
    d = ImageDraw.Draw(im)
    d.arc([(ox + .39 * sw_w) * k, (oy - .085 * sw_h) * k, (ox + .61 * sw_w) * k, (oy + .135 * sw_h) * k], 14, 166, fill=INK,
          width=int(5 * k))
    d.arc([(ox + .39 * sw_w) * k, (oy - .085 * sw_h) * k, (ox + .61 * sw_w) * k, (oy + .135 * sw_h) * k], 16, 164,
          fill=ROSE, width=int(2.4 * k))

    # ---- what came loose ---------------------------------------------------------------------------------------------
    critters = [("b", .80, .14, 1.0, TEAL, .2), ("m", .92, .34, 1.05, CREAM, .35), ("b", .72, .46, .72, ROSE, -.1),
                ("b", .93, .62, .88, MUSTARD, .3), ("m", .78, .80, .9, PLUM, -.4), ("m", .955, .09, .55, MUSTARD, .7),
                ("b", .76, .94, .55, TEAL, .05)]
    targets = [(w * fx, h * fy) for _, fx, fy, *_ in critters]
    for i, (r, (x, y, col)) in enumerate(ends):
        if i % 2:
            continue
        tx, ty = min(range(len(targets)), key=lambda j: abs(targets[j][1] - y) + rng.random() * 20), None
        tx, ty = targets[tx]
        go = rng.uniform(.45, 1.0)
        ex, ey = x + (tx - x) * go, y + (ty - y) * go + rng.uniform(-8, 8)
        p1 = (x + rng.uniform(14, 40) * grow, y + rng.uniform(-10, 16) * grow)
        p2 = ((x + ex) / 2 + rng.uniform(-12, 22) * grow, ey + rng.uniform(-26, 26) * grow)
        yarn(d, _bez((x, y), p1, p2, (ex, ey)), col, k, 2.1 * grow, 1.7 * grow, rng.random() * 6)
    for i, (what, fx, fy, s, col, a) in enumerate(critters):
        x, y = w * fx, h * fy
        r = 17 * s * grow
        if what == "b":
            bird(d, x, y, r, col, k, 1 if i % 3 != 2 else -1, a)
        else:
            moth(d, x, y, r, col, k, a)
    for _ in range(16):                                        # snipped bits drifting
        x, y = rng.uniform(w * .66, w * .99), rng.uniform(h * .03, h * .98)
        col = rng.choice([ROSE, TEAL, MUSTARD, CREAM])
        a = rng.uniform(0, 6.3)
        yarn(d, _bez((x, y), (x + 4 * math.cos(a), y - 5), (x + 7 * math.cos(a) + 3, y + 5), (x + 11 * math.cos(a), y + 2 * math.sin(a)), 14),
             col, k, 1.6 * grow, .9, a)
    return im


# ---- stitched lettering: F R A Y Z on a chart, each square one stitch --------------------------------------------------
LETTERS = {
    "F": ["#####", "#....", "#....", "####.", "#....", "#....", "#...."],
    "R": ["####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"],
    "A": [".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"],
    "Y": ["#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."],
    "Z": ["#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"],
}


def wordmark(width, k=4, col=INK, under=CREAM, loose=True):
    """RGBA: the word in stitches, `width` flat px wide; the last letter frays. Returns (image, flat height)."""
    units = 5 * 5 + 4 * 1.4
    u = width / units
    hh = u * 7 * .96
    pad = u * 2
    im = Image.new("RGBA", (int((width + 2 * pad) * k), int((hh + 2 * pad) * k)), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    rng = random.Random(5)
    for li, ch in enumerate("FRAYZ"):
        for r, row in enumerate(LETTERS[ch]):
            for c, v in enumerate(row):
                if v != "#":
                    continue
                x = pad + (li * 6.4 + c + .5) * u
                y = pad + (r + .5) * u * .96
                dx = dy = ang = 0.0
                if loose and li == 4 and c >= 3 and r > 1:
                    dx, dy, ang = rng.uniform(0, u * .6), rng.uniform(-u * .2, u * .5), rng.uniform(-.5, .5)
                _v_stitch(d, x + dx, y + dy, u * 1.2, u * 1.16, col, k, ang)
    if loose:
        x0, y0 = pad + (4 * 6.4 + 4.5) * u, pad + 6.2 * u
        yarn(d, _bez((x0, y0), (x0 + u * 1.4, y0 + u * .6), (x0 + u * .6, y0 - u * 2.0), (x0 + u * 1.9, y0 - u * 1.7)), col, k, u * .3, u * .12)
    return im, hh + 2 * pad
