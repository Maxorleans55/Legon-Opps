"""Legon Ops - worn metal for the first-person weapons: red = roughness changes, green = small colour changes. Tileable.
    python3 make_gun_wear.py <output.png>"""
import sys
import numpy as np
from PIL import Image
rng = np.random.default_rng(7); N = 512
def noise(beta, stretch=1.0):
    f = np.fft.fftfreq(N); fx, fy = np.meshgrid(f, f * stretch); r = np.hypot(fx, fy); r[0, 0] = 1
    a = np.fft.ifft2(np.fft.fft2(rng.normal(size=(N, N))) * r ** -beta).real
    return (a - a.mean()) / a.std()
grain, blotch, brush = noise(.4), noise(1.7), noise(1.1, .06)
scratch = np.zeros((N, N))
for _ in range(90):
    x, y, a, l = rng.uniform(0, N), rng.uniform(0, N), rng.normal(0, .5), int(rng.uniform(12, 90)); d = rng.uniform(.2, .9)
    for t in range(l): scratch[int(y + t * np.sin(a)) % N, int(x + t * np.cos(a)) % N] = d
rough = np.clip(.5 + .10 * blotch + .05 * grain + .05 * brush - .28 * scratch, 0, 1)
tone = np.clip(.5 + .07 * blotch + .06 * grain + .05 * brush + .30 * scratch, 0, 1)
Image.fromarray((np.dstack([rough, tone, np.full((N, N), .5)]) * 255).astype(np.uint8)).save(sys.argv[1])
