"""Legon Ops - draws the interface pictures (Art/UI) and the tiling surface textures (Art/Surfaces).
Run from the project folder:  python Tools/Art/make_textures.py      (needs numpy, scipy and Pillow)
Surface textures are grey: 0.5 leaves the material's colour unchanged. The weapon icons are the side view of the
game's own gun models (CC0, Quaternius)."""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy.ndimage import gaussian_filter

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UI, SURF, GUNS = (os.path.join(ROOT, *p) for p in (("Art", "UI"), ("Art", "Surfaces"), ("Content", "LegonOps", "Guns")))
N = 512
rng = np.random.default_rng(7)


def noise(sx, sy=None):
    a = gaussian_filter(rng.standard_normal((N, N)), (sy or sx, sx), mode="wrap")
    return (a - a.mean()) / a.std()


def save(name, a):
    Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8)).convert("RGB").save(os.path.join(SURF, name + ".png"))


# short grass: fine upright strokes over soft clumps
save("T_LOGrass", 0.5 + 0.075 * noise(0.8, 3.0) + 0.055 * noise(2.2, 0.9) + 0.05 * noise(9) + 0.03 * noise(26))
# painted plaster: faint stains, streaks from the rain and a little grain
save("T_LOPlaster", 0.5 + 0.020 * noise(30) + 0.016 * noise(3, 60) + 0.012 * noise(0.8))
save("T_LOAsphalt", 0.5 + 0.075 * noise(0.8) + 0.03 * noise(5) + 0.025 * noise(40))
save("T_LOMacro", 0.5 + 0.12 * noise(45) + 0.06 * noise(14))
# clay pan tiles: 4 columns and 3 overlapping rows
y, x = np.mgrid[0:N, 0:N] / N
row = y * 3
col = x * 4 + 0.5 * (np.floor(row) % 2)
r = row % 1.0
barrel = np.cos((col % 1.0 - 0.5) * 2 * np.pi)
cell = (np.floor(row).astype(int) * 7 + (np.floor(col).astype(int) % 4) * 3) % 12
tone = np.linspace(-0.07, 0.07, 12)[rng.permutation(12)][cell]
save("T_LORoofTile", 0.50 + 0.13 * barrel + tone + 0.05 * r - 0.30 * np.exp(-((r) / 0.07) ** 2) + 0.02 * noise(1.2))


def icon(name, src, w=512, h=176):
    vs, fs = [], []
    for line in open(os.path.join(GUNS, src + "_obj.txt")):
        q = line.split()
        if q and q[0] == "v":
            vs.append((float(q[1]), float(q[2])))
        elif q and q[0] == "f":
            fs.append([int(a.split("/")[0]) - 1 for a in q[1:]])
    v = np.array(vs)
    lo, hi = v.min(0), v.max(0)
    k = min((w - 24) / (hi - lo)[0], (h - 24) / (hi - lo)[1]) * 4
    c = (lo + hi) / 2
    pts = [((a[0] - c[0]) * k + w * 2, h * 2 - (a[1] - c[1]) * k) for a in v]
    im = Image.new("L", (w * 4, h * 4))
    d = ImageDraw.Draw(im)
    for f in fs:
        d.polygon([pts[i] for i in f], fill=255)
    a = im.resize((w, h), Image.LANCZOS)
    out = Image.new("RGBA", (w, h), (255, 255, 255, 0))
    out.putalpha(a)
    out.save(os.path.join(UI, name + ".png"))


icon("T_LOIconRifle", "AssaultRifle2_1")
icon("T_LOIconShotgun", "Shotgun_1")
icon("T_LOIconPistol", "Pistol_1", 256, 176)


def alpha(name, a):
    h, w = a.shape
    out = np.full((h, w, 4), 255, np.uint8)
    out[..., 3] = (np.clip(a, 0, 1) * 255).astype(np.uint8)
    Image.fromarray(out, "RGBA").save(os.path.join(UI, name + ".png"))


# vignette for damage, a left-to-right fade for the menu panel, a soft round glow
yy, xx = np.mgrid[-1:1:256j, -1:1:256j]
d = (np.abs(xx) ** 3 + np.abs(yy) ** 3) ** (1 / 3)
alpha("T_LOVignette", np.clip((d - 0.55) / 0.55, 0, 1) ** 1.8)
alpha("T_LOFade", np.repeat((1 - np.linspace(0, 1, 256)[None, :] ** 2.2), 16, 0))
alpha("T_LOGlowUI", np.clip(1 - np.hypot(xx, yy), 0, 1) ** 2)
# a round medkit / grenade / headshot set, drawn large and scaled down
for name in ("Grenade", "Head"):
    im = Image.new("L", (512, 512))
    g = ImageDraw.Draw(im)
    if name == "Grenade":
        g.ellipse((110, 170, 402, 482), fill=255)
        g.rectangle((206, 92, 306, 182), fill=255)
        g.polygon([(306, 92), (420, 150), (440, 300), (404, 300), (384, 172), (300, 132)], fill=255)
        g.ellipse((120, 40, 216, 136), outline=255, width=22)
        for q in (262, 330, 398):
            g.line((112, q, 400, q), fill=0, width=12)
    else:
        g.ellipse((96, 50, 416, 370), fill=255)
        g.rounded_rectangle((170, 320, 342, 460), 40, fill=255)
        for cx in (190, 322):
            g.ellipse((cx - 44, 180, cx + 44, 268), fill=0)
    im = im.resize((128, 128), Image.LANCZOS)
    out = Image.new("RGBA", (128, 128), (255, 255, 255, 0))
    out.putalpha(im)
    out.save(os.path.join(UI, "T_LOIcon%s.png" % name))
print("done")
