"""Legon Ops - packs the simulated effects into 8 x 8 flipbooks and draws the muzzle flames and decals (Art/FX).

    gcc -O3 -march=native -ffast-math -fopenmp Tools/Art/fire_sim.c -lm -o fire_sim
    ./fire_sim explosion boom.raw && ./fire_sim puff puff.raw
    python Tools/Art/make_fx_textures.py boom.raw puff.raw

Flipbooks: R = how lit the smoke is, G = how hot the fire is, A = cover."""
import os
import sys
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "Art", "FX")
os.makedirs(OUT, exist_ok=True)
rng = np.random.default_rng(11)


def save(name, rgba):
    Image.fromarray((np.clip(rgba, 0, 1) * 255).astype(np.uint8), "RGBA").save(os.path.join(OUT, name + ".png"))


for name, path in (("T_LOFlipBoom", sys.argv[1]), ("T_LOFlipPuff", sys.argv[2])):
    a = np.fromfile(path, np.uint8).reshape(8, 8, 256, 256, 4).transpose(0, 2, 1, 3, 4).reshape(2048, 2048, 4)
    Image.fromarray(a, "RGBA").save(os.path.join(OUT, name + ".png"))

S = 256
yy, xx = np.mgrid[-1:1:S * 1j, -1:1:S * 1j]
r, th = np.hypot(xx, yy), np.arctan2(yy, xx)


def wobble(n, sm):
    k = gaussian_filter(rng.standard_normal(720), sm, mode="wrap")
    k = (k - k.min()) / (k.max() - k.min())
    return k[((th + np.pi) / (2 * np.pi) * 719).astype(int)]


# four muzzle flashes seen from the front: a hot core and a few uneven petals
cells = []
for v in range(4):
    petals = 0.16 + 0.72 * wobble(0, 9) ** 2.4 * (0.75 + 0.25 * wobble(0, 2))
    core = np.exp(-(r / 0.15) ** 2) * 1.2
    flame = np.clip(1 - r / petals, 0, 1) ** 1.3
    grain = 0.75 + 0.25 * gaussian_filter(rng.standard_normal((S, S)), 3) * 6
    cells.append(np.clip(core + flame * np.clip(grain, 0.4, 1.3) + 0.10 * np.exp(-(r / 0.42) ** 2), 0, 1) * np.clip((1 - r) * 5, 0, 1))
star = np.block([[cells[0], cells[1]], [cells[2], cells[3]]])
# four flames seen from the side: they leave the barrel on the left and tear apart to the right
cells = []
for v in range(4):
    x = (xx + 1) / 2
    n1 = gaussian_filter(rng.standard_normal((S, S)), (5, 16)); n1 /= n1.std()
    n2 = gaussian_filter(rng.standard_normal((S, S)), (2.5, 7)); n2 /= n2.std()
    width = 0.05 + 0.46 * np.sin(np.clip(x * 1.18, 0, 1) * np.pi) ** 0.8 * (1 - 0.35 * x)
    body = np.clip(1 - np.abs(yy + 0.05 * n1 * x) / width, 0, 1)
    f = body * np.clip(1.25 - x * 1.15 + 0.30 * n2 * x, 0, 1.2)
    f += 0.7 * np.exp(-((x - 0.10) / 0.10) ** 2 - (yy / 0.07) ** 2)
    cells.append(np.clip(f, 0, 1) ** 1.15 * np.clip(x * 14, 0, 1) * np.clip((1 - x) * 8, 0, 1))
side = np.block([[cells[0], cells[1]], [cells[2], cells[3]]])
for name, g in (("T_LOMuzzleFront", star), ("T_LOMuzzleSide", side)):
    save(name, np.stack([np.ones_like(g), g, np.zeros_like(g), g], -1))

# decals: colour in RGB, cover in A
crack = wobble(0, 3)
hole = np.clip((0.17 - r) * 30, 0, 1)
chip = np.clip((0.30 + 0.24 * wobble(0, 12) + 0.05 * crack - r) * 9, 0, 1)
dust = np.exp(-(r / 0.52) ** 2) * 0.42
lum = 0.62 * (1 - hole) + 0.02 + 0.10 * gaussian_filter(rng.standard_normal((S, S)), 1.5) * 4
a = np.clip(np.maximum(np.maximum(hole, chip * 0.92), dust), 0, 1) * np.clip((1 - r) * 6, 0, 1)
lum = np.where(chip > 0.4, lum, 0.16)
save("T_LODecalBullet", np.stack([lum, lum * 0.97, lum * 0.91, a], -1))
n = gaussian_filter(rng.standard_normal((S, S)), 7); n /= n.std()
rays = wobble(0, 2.2)
a = np.clip(1.18 - r / (0.52 + 0.40 * rays), 0, 1) ** 0.9 * np.clip(0.86 + 0.14 * n, 0, 1) * np.clip((1 - r) * 5, 0, 1)
g = 0.018 + 0.03 * np.clip(r, 0, 1)
save("T_LODecalScorch", np.stack([g * 1.1, g, g * 0.9, a * 0.93], -1))
print("done", os.listdir(OUT))
