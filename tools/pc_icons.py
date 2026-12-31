"""Thornhollow icon designs, drawn from scratch (no game art). pc_icons.py <out dir>"""
import math
import os
import random
import sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter

S = 1024          # final design size
K = 2             # supersampling
W = S * K
out = sys.argv[1]
os.makedirs(out, exist_ok=True)


def radial(cx, cy, r, stops, size=W):
    """Radial gradient image. stops: [(0..1, (r,g,b,a)), ...]"""
    n = 512
    lut = []
    for i in range(n):
        t = i / (n - 1)
        for (a, ca), (b, cb) in zip(stops, stops[1:]):
            if a <= t <= b:
                f = (t - a) / (b - a)
                lut.append(tuple(round(x + (y - x) * f) for x, y in zip(ca, cb)))
                break
    img = Image.new("RGBA", (size, size), stops[-1][1])
    d = ImageDraw.Draw(img)
    for i in range(n - 1, -1, -1):
        rr = r * i / (n - 1)
        d.ellipse([cx - rr, cy - rr, cx + rr, cy + rr], fill=lut[i])
    return img


def rounded_mask(rad=0.22):
    m = Image.new("L", (W, W), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, W - 1, W - 1], W * rad, fill=255)
    return m


def glow(layer, blur, gain=1.0):
    g = layer.filter(ImageFilter.GaussianBlur(blur))
    if gain != 1.0:
        g.putalpha(g.getchannel("A").point(lambda v: min(255, int(v * gain))))
    return g


def vine(d, pts, widths, fill, off=(0, 0)):
    for (x, y), w in zip(pts, widths):
        d.ellipse([x - w + off[0], y - w + off[1], x + w + off[0], y + w + off[1]], fill=fill)


def thorn(d, x, y, ang, length, base, fill, curve=0.35):
    """A curved spike growing from (x, y) in direction ang."""
    nx, ny = math.cos(ang + math.pi / 2), math.sin(ang + math.pi / 2)
    a, b = [], []
    for i in range(13):
        t = i / 12
        bend = curve * t * t * length
        px = x + math.cos(ang) * length * t + nx * bend
        py = y + math.sin(ang) * length * t + ny * bend
        w = base * (1 - t) ** 0.85
        a.append((px + nx * w, py + ny * w))
        b.append((px - nx * w, py - ny * w))
    d.polygon(a + b[::-1], fill=fill)


def ring_points(cx, cy, r, wob, n, phase, waves=5, squash=1.0):
    pts = []
    for i in range(n):
        a = 2 * math.pi * i / n
        rr = r + wob * math.sin(waves * a + phase)
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a) * squash))
    return pts


def draw_ring(layer, cx, cy, r, wob, w, phases, dark, mid, light, thorns, seed, tl):
    rnd = random.Random(seed)
    n = 1500
    d = ImageDraw.Draw(layer)
    strands = [ring_points(cx, cy, r, wob, n, p) for p in phases]
    for i in range(thorns):
        k = int((i + rnd.uniform(-0.22, 0.22)) / thorns * n) % n
        pts = strands[i % len(strands)]
        x, y = pts[k]
        out_ = math.atan2(y - cy, x - cx)
        inward = i % 3 == 2
        ang = out_ + (math.pi if inward else 0) + rnd.uniform(-0.35, 0.35)
        ln = tl * (0.55 if inward else rnd.uniform(0.85, 1.25))
        thorn(d, x, y, ang, ln, w * 0.95, dark, 0.35 if i % 2 else -0.35)
        thorn(d, x - w * 0.12, y - w * 0.16, ang, ln * 0.86, w * 0.5, mid, 0.35 if i % 2 else -0.35)
    # weave: each strand's upper half-wave is drawn over the other strand's lower one
    m = len(strands)
    waves = 5
    for layer_no in range(2):
        for j in range(m):
            for s in range(2 * waves):
                if (s + j) % 2 != layer_no:
                    continue
                start = (s * math.pi + math.pi / 2 - phases[j]) / waves
                i0 = int(start / (2 * math.pi) * n)
                ln = n // (2 * waves)
                idx = [(i0 + q) % n for q in range(-2, ln + 2)]
                p = [strands[j][q] for q in idx]
                vine(d, p, [w * 1.13] * len(p), dark)
        for j in range(m):
            for s in range(2 * waves):
                if (s + j) % 2 != layer_no:
                    continue
                start = (s * math.pi + math.pi / 2 - phases[j]) / waves
                i0 = int(start / (2 * math.pi) * n)
                ln = n // (2 * waves)
                p = [strands[j][(i0 + q) % n] for q in range(-8, ln + 8)]
                vine(d, p, [w * 0.88] * len(p), mid)
                hl = [strands[j][(i0 + q) % n] for q in range(ln // 5, ln - ln // 5)]
                hw = [w * 0.24 * math.sin(math.pi * q / max(1, len(hl) - 1)) for q in range(len(hl))]
                vine(d, hl, hw, light, (-w * 0.30, -w * 0.38))


def finish(img, name, mask=None):
    if mask is not None:
        img.putalpha(ImageChops.multiply(img.getchannel("A"), mask))
    img = img.resize((S, S), Image.LANCZOS)
    img.save(os.path.join(out, name + ".png"))
    return img


def design_a():
    """Ring of thorns around a glowing teal hollow."""
    c = W / 2
    img = radial(c, c, W * 0.74, [(0, (18, 44, 58, 255)), (0.6, (9, 20, 34, 255)), (1, (4, 8, 18, 255))])
    img.alpha_composite(radial(c, c, W * 0.44, [(0, (90, 255, 225, 190)), (0.55, (20, 190, 180, 120)), (1, (0, 190, 180, 0))]))
    img.alpha_composite(radial(c, c, W * 0.245, [(0, (255, 252, 214, 255)), (0.22, (255, 226, 120, 255)), (0.5, (72, 236, 205, 255)), (0.86, (10, 126, 138, 255)), (0.97, (6, 70, 88, 255)), (1, (6, 70, 88, 0))]))
    ring = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    draw_ring(ring, c, c, W * 0.312, W * 0.026, W * 0.034, (0, math.pi), (12, 9, 20, 255), (74, 52, 84, 255), (176, 146, 176, 255), 18, 4, W * 0.125)
    sh = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    sh.putalpha(ring.getchannel("A").filter(ImageFilter.GaussianBlur(W * 0.010)).point(lambda v: int(v * 0.75)))
    img.alpha_composite(sh)
    img.alpha_composite(ring)
    img.alpha_composite(glow(radial(c, c, W * 0.29, [(0, (130, 255, 225, 120)), (0.7, (60, 230, 205, 60)), (1, (60, 230, 205, 0))]), W * 0.012))
    return finish(img, "A_thorn_ring", rounded_mask())


def night_scene():
    img = Image.new("RGBA", (W, W))
    d = ImageDraw.Draw(img)
    for y in range(W):
        k = (y / W) ** 1.1
        d.line([(0, y), (W, y)], fill=tuple(round(p + (q - p) * k) for p, q in zip((22, 16, 60), (24, 140, 140))) + (255,))
    rnd = random.Random(9)
    for _ in range(40):
        x, y, r = rnd.uniform(0, W), rnd.uniform(0, W * 0.5), rnd.uniform(2, 5) * K
        d.ellipse([x - r, y - r, x + r, y + r], fill=(220, 240, 255, 200))
    mx, my, mr = W / 2, W * 0.42, W * 0.175
    img.alpha_composite(radial(mx, my, W * 0.42, [(0, (255, 226, 140, 210)), (0.45, (255, 200, 110, 90)), (1, (255, 190, 90, 0))]))
    img.alpha_composite(radial(mx, my, mr, [(0, (255, 252, 230, 255)), (0.7, (255, 240, 184, 255)), (0.98, (252, 212, 120, 255)), (1, (252, 212, 120, 0))]))
    d = ImageDraw.Draw(img)
    for base, amp, col, ph in ((0.66, 0.045, (18, 96, 106, 255), 0.4), (0.74, 0.050, (9, 54, 70, 255), 2.6)):
        pts = [(x, W * (base + amp * math.sin(x / W * 6.0 + ph))) for x in range(0, W + 1, 16)]
        d.polygon(pts + [(W, W), (0, W)], fill=col)
    # a winding path down into the hollow, catching the light
    l, r = [], []
    for i in range(80):
        k = i / 79
        y = W * (0.72 + 0.28 * k)
        x = W * (0.5 + 0.055 * math.sin(k * 5.2))
        w = W * (0.006 + 0.075 * k * k)
        l.append((x - w, y)); r.append((x + w, y))
    d.polygon(l + r[::-1], fill=(250, 214, 128, 255))
    return img


def design_b():
    """Night view into a hollow, framed by dark thorns growing in from the edge."""
    img = night_scene()
    c = W / 2
    fr = Image.new("L", (W, W), 0)
    f = ImageDraw.Draw(fr)
    f.rectangle([0, 0, W, W], fill=255)
    hole = [(c + W * (0.375 + 0.018 * math.sin(5 * a + 1)) * math.cos(a), c + W * (0.375 + 0.018 * math.sin(5 * a + 1)) * math.sin(a)) for a in (2 * math.pi * i / 720 for i in range(720))]
    f.polygon(hole, fill=0)
    rnd = random.Random(12)
    for i in range(15):
        a = 2 * math.pi * (i + rnd.uniform(-0.2, 0.2)) / 15
        thorn(f, c + W * 0.40 * math.cos(a), c + W * 0.40 * math.sin(a), a + math.pi + rnd.uniform(-0.55, 0.55), W * rnd.uniform(0.10, 0.155), W * 0.034, 255, 0.35 if i % 2 else -0.35)
    ink = Image.new("RGBA", (W, W), (9, 8, 24, 255)); ink.putalpha(fr); img.alpha_composite(ink)
    edge = ImageChops.subtract(fr, fr.filter(ImageFilter.MinFilter(17)))
    rim = Image.new("RGBA", (W, W), (96, 232, 214, 0)); rim.putalpha(edge.point(lambda v: int(v * 0.8))); img.alpha_composite(rim)
    return finish(img, "B_moonlit_hollow", rounded_mask())


def design_d():
    """The moonlit hollow inside a woven ring of thorns, no background square."""
    c = W / 2
    disc = Image.new("L", (W, W), 0)
    ImageDraw.Draw(disc).ellipse([c - W * .345, c - W * .345, c + W * .345, c + W * .345], fill=255)
    scene = night_scene().resize((int(W * .74), int(W * .74)), Image.LANCZOS)
    img = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    img.paste(scene, (int(W * .13), int(W * .13)))
    img.putalpha(ImageChops.multiply(img.getchannel("A"), disc))
    ring = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    draw_ring(ring, c, c, W * 0.352, W * 0.026, W * 0.036, (0, math.pi), (16, 10, 20, 255), (196, 134, 48, 255), (255, 226, 150, 255), 15, 7, W * 0.125)
    img.alpha_composite(ring)
    return finish(img, "D_gold_thorn_hollow")


def design_c():
    """Carved T made of thorn wood on a stone disc."""
    c = W / 2
    img = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    img.alpha_composite(radial(c, c, W * 0.49, [(0, (24, 74, 84, 255)), (0.72, (12, 36, 50, 255)), (0.995, (6, 18, 30, 255)), (1, (0, 0, 0, 0))]))
    d = ImageDraw.Draw(img)
    d.ellipse([W * .012, W * .012, W * .988, W * .988], outline=(232, 184, 84, 255), width=int(W * 0.022))
    d.ellipse([W * .045, W * .045, W * .955, W * .955], outline=(120, 84, 34, 255), width=int(W * 0.006))
    t = Image.new("L", (W, W), 0)
    f = ImageDraw.Draw(t)
    q = W
    # letter: tapered stem, sweeping arms, thorns
    f.polygon([(.435*q, .30*q), (.565*q, .30*q), (.545*q, .72*q), (.50*q, .87*q), (.455*q, .72*q)], fill=255)
    top, low = [], []
    for i in range(101):
        u = i / 100 * 2 - 1
        x = c + u * .335 * q
        mid = .275 * q + .055 * q * u * u - .012 * q
        h = .066 * q * (1 - abs(u) ** 2.6) + .002 * q
        top.append((x, mid - h)); low.append((x, mid + h))
    f.polygon(top + low[::-1], fill=255)
    for x, y, a, l, b, cv in ((.27, .285, -2.0, .11, .030, -.3), (.73, .285, -1.14, .11, .030, .3), (.40, .235, -1.85, .10, .028, -.25), (.60, .235, -1.29, .10, .028, .25),
                              (.46, .46, 2.70, .135, .034, .35), (.54, .56, .44, .135, .034, -.35), (.465, .67, 2.6, .095, .026, .35),
                              (.31, .32, 1.9, .08, .024, .3), (.69, .32, 1.24, .08, .024, -.3)):
        thorn(f, x*q, y*q, a, l*q, b*q, 255, cv)
    halo = Image.new("RGBA", (W, W), (64, 240, 210, 0)); halo.putalpha(t.filter(ImageFilter.GaussianBlur(W * .040)).point(lambda v: min(255, int(v * 1.15))))
    disc = Image.new("L", (W, W), 0); ImageDraw.Draw(disc).ellipse([W*.03, W*.03, W*.97, W*.97], fill=255)
    halo.putalpha(ImageChops.multiply(halo.getchannel("A"), disc)); img.alpha_composite(halo)
    grad = Image.new("RGBA", (W, W)); g = ImageDraw.Draw(grad)
    for y in range(W):
        k = min(1, max(0, (y / W - .13) / .74))
        g.line([(0, y), (W, y)], fill=tuple(round(a + (b - a) * k) for a, b in zip((255, 240, 184), (232, 150, 44))) + (255,))
    dark = Image.new("RGBA", (W, W), (8, 14, 22, 0)); dark.putalpha(t.filter(ImageFilter.MaxFilter(21)).filter(ImageFilter.GaussianBlur(3))); img.alpha_composite(dark)
    grad.putalpha(t); img.alpha_composite(grad)
    lite = Image.new("RGBA", (W, W), (255, 255, 240, 0)); lite.putalpha(ImageChops.subtract(t, ImageChops.offset(t, int(W*.006), int(W*.008))).point(lambda v: int(v * .7))); img.alpha_composite(lite)
    return finish(img, "C_thorn_T")


icons = [design_a(), design_b(), design_c(), design_d()]
from PIL import ImageFont
font = ImageFont.truetype("C:/Windows/Fonts/segoeuib.ttf", 34)
sheet = Image.new("RGB", (1960, 760), (32, 34, 40))
dr = ImageDraw.Draw(sheet)
for i, ic in enumerate(icons):
    x = 40 + i * 480
    big = ic.resize((430, 430), Image.LANCZOS)
    dr.text((x + 200, 14), "ABCD"[i], font=font, fill=(240, 240, 240))
    sheet.paste(big, (x, 70), big)
    sx = x
    for s in (128, 64, 48, 32, 16):
        im = ic.resize((s, s), Image.LANCZOS)
        sheet.paste(im, (sx, 550 + (128 - s) // 2), im)
        sx += s + 18
sheet.save(os.path.join(out, "icon_choices.png"))
