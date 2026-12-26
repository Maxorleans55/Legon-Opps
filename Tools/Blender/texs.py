"""Student textures: MakeHuman CC0 pictures recoloured to navy, gold and white, logos taken out."""
import os
import numpy as np
from PIL import Image, ImageFilter
from mh import HF
lin2s = lambda c: np.where(np.array(c) <= .0031308, np.array(c) * 12.92, 1.055 * np.maximum(np.array(c), 1e-9) ** (1 / 2.4) - .055)
def rd(p, size=None):
    im = Image.open(HF + "/" + p + ".webp")
    if size: im = im.resize((size, size), Image.LANCZOS)
    return im
def lum(a): return a[..., 0] * .3 + a[..., 1] * .59 + a[..., 2] * .11
def tint(l, mean, col, strength=1.0):
    k = 1 + (l / mean - 1) * strength
    return np.clip(lin2s(col)[None, None] * np.clip(k, .25, 1.9)[..., None], 0, 1)
def cloth(suit, top, trim, legs, tris, logo=None, out=None):
    """tris: {"shirt": uv triangles, "legs": ..., "shoes": ...}, so each part of the picture is coloured by what it is used for"""
    from PIL import ImageDraw
    a = np.asarray(rd("textures/clothes-" + suit).convert("RGB")).astype(float) / 255
    n = a.shape[0]
    def mask(k):
        im = Image.new("L", (n, n)); d = ImageDraw.Draw(im)
        for t in tris[k]: d.polygon([tuple(q) for q in np.asarray(t) * n], fill=255, outline=255)
        return np.asarray(im.filter(ImageFilter.MaxFilter(7))) > 0
    M = {k: mask(k) for k in tris}
    if logo is not None:          # cover the print with cloth from beside it
        cx, cy, r = [int(x * n) for x in logo[:3]]
        yy, xx = np.mgrid[0:n, 0:n]
        m = np.clip((r - np.hypot(xx - cx, yy - cy)) / (r * .12), 0, 1)[..., None]
        a = a * (1 - m) + np.roll(a, int(r * 2.05) * logo[4], logo[3]) * m
    l = lum(a)
    shirt = M["shirt"]
    blue = shirt & (a[..., 2] > a[..., 0] + .06)
    orange = shirt & (a[..., 0] > a[..., 2] + .08)
    dark = shirt & blue & (a[..., 0] < .10) & (l < .27)
    base = np.median(l[blue]) if blue.any() else np.median(l[shirt])
    o = tint(l, base, top)
    soft = np.asarray(Image.fromarray((np.maximum(orange, dark) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(.8))).astype(float)[..., None] / 255
    lo = np.median(l[orange]) if orange.any() else .5
    t = tint(np.where(orange, l / lo, l / max(.05, np.median(l[dark]) if dark.any() else .2)), 1, trim, .35)
    o = o * (1 - soft) + t * soft
    lg = M["legs"] & ~shirt
    o = np.where(lg[..., None], tint(l, np.median(l[lg]), legs, .5), o)
    if "shoes" in M: o = np.where((M["shoes"] & ~shirt & ~lg)[..., None], a, o)
    Image.fromarray((o * 255).astype(np.uint8)).save(out)
def plain(p, out, col=None, strength=1.0, size=None, alpha=False, gain=1.0):
    im = rd(p, size)
    a = np.asarray(im.convert("RGBA")).astype(float) / 255
    c = a[..., :3]
    if col is not None:
        l = lum(c); c = tint(l, max(.03, np.median(l[a[..., 3] > .4])), col, strength)
    o = np.dstack([np.clip(c * gain, 0, 1), a[..., 3]]) if alpha else np.clip(c * gain, 0, 1)
    Image.fromarray((o * 255).astype(np.uint8)).save(out)
