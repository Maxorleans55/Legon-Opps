"""Legon Ops - draws the high-definition interface artwork into Art/UI (needs cairocffi, numpy, Pillow, scipy).
    python Tools/Art/make_ui_kit.py
T_LOKit        one sheet with every shape the HUD is built from: smooth cut-corner panels, their thin edge, light and
               shadow, key caps, rings, soft-edged lines. The places are the constants in Source/LegonOps/LOHUD.cpp.
T_LOIc*        menu icons
T_LOMission*   a map picture for each mission, from the real campus (legon-campus.json, (c) OpenStreetMap contributors)
"""
import json, math, os
import cairocffi as cairo
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UI = os.path.join(ROOT, "Art", "UI")
os.makedirs(UI, exist_ok=True)


def white(name, a):
    h, w = a.shape
    o = np.full((h, w, 4), 255, np.uint8); o[..., 3] = (np.clip(a, 0, 1) * 255 + .5).astype(np.uint8)
    Image.fromarray(o, "RGBA").save(os.path.join(UI, name + ".png"))


def paint(w, h, f):
    s = cairo.ImageSurface(cairo.FORMAT_A8, w, h); c = cairo.Context(s); c.set_source_rgba(1, 1, 1, 1)
    c.set_line_join(cairo.LINE_JOIN_ROUND); c.set_line_cap(cairo.LINE_CAP_ROUND); f(c); s.flush()
    return np.frombuffer(bytes(s.get_data()), np.uint8).reshape(h, s.get_stride())[:, :w].astype(float) / 255


# ------------------------------------------------------------------------------------------------ the kit
K = np.zeros((1024, 1024))
def put(x, y, a): K[y:y + a.shape[0], x:x + a.shape[1]] = a
def cut(c, x, y, w, h, k):
    c.move_to(x + k, y); c.line_to(x + w, y); c.line_to(x + w, y + h - k); c.line_to(x + w - k, y + h); c.line_to(x, y + h); c.line_to(x, y + k); c.close_path()
def rnd(c, x, y, w, h, r):
    c.new_sub_path()
    for cx, cy, a in ((x + w - r, y + r, -90), (x + w - r, y + h - r, 0), (x + r, y + h - r, 90), (x + r, y + r, 180)): c.arc(cx, cy, r, math.radians(a), math.radians(a + 90))
    c.close_path()

full = paint(256, 256, lambda c: (cut(c, 0, 0, 256, 256, 40), c.fill()))
put(16, 16, full)                                                         # panel
def edge(c): cut(c, 2.5, 2.5, 251, 251, 39); c.set_line_width(5); c.set_line_join(cairo.LINE_JOIN_MITER); c.stroke()
put(288, 16, paint(256, 256, edge))                                       # its edge
put(560, 16, full * (np.linspace(1, 0, 256)[:, None] ** 1.6))             # light from above
sh = np.zeros((384, 384)); sh[64:320, 64:320] = full
put(16, 288, gaussian_filter(sh, 20))                                     # shadow / glow (64 wider on every side)
put(832, 16, paint(128, 128, lambda c: (rnd(c, 0, 0, 128, 128, 28), c.fill())))           # key cap
put(832, 160, paint(128, 128, lambda c: (rnd(c, 4, 4, 120, 120, 25), c.set_line_width(8), c.stroke())))
put(416, 288, paint(128, 128, lambda c: (c.arc(64, 64, 62, 0, 7), c.fill())))             # disc
put(560, 288, paint(128, 128, lambda c: (c.arc(64, 64, 56, 0, 7), c.set_line_width(12), c.stroke())))
put(704, 288, paint(128, 128, lambda c: (c.move_to(64, 2), c.line_to(126, 64), c.line_to(64, 126), c.line_to(2, 64), c.close_path(), c.fill())))
prof = np.clip((31.5 - np.abs(np.arange(64) - 31.5)) / 15, 0, 1)            # line: solid in the middle, soft sides
put(848, 304, np.repeat(prof[:, None], 128, 1))
put(416, 432, paint(128, 128, lambda c: (c.move_to(64, 6), c.line_to(116, 118), c.line_to(64, 90), c.line_to(12, 118), c.close_path(), c.fill())))   # arrow
put(560, 432, np.ones((64, 64)))                                          # plain white
def hatch(c):
    c.set_line_width(5)
    for i in range(-8, 9): c.move_to(i * 32, 256); c.line_to(i * 32 + 256, 0)
    c.stroke()
put(16, 704, paint(256, 256, hatch) * np.linspace(1, 0, 256)[None, :] ** 1.3)             # fine diagonal lines that fade out
put(288, 704, np.repeat(np.linspace(1, 0, 256)[:, None] ** 1.3, 64, 1))   # downward fade
white("T_LOKit", K)


# ------------------------------------------------------------------------------------------------ icons, 24 x 24 units
def icon(name, f, n=256):
    def g(c): c.scale(n / 24, n / 24); c.set_line_width(1.9); f(c)
    white("T_LOIc" + name, paint(n, n, g))
def lines(c, *ps):
    for p in ps:
        c.move_to(*p[0])
        for q in p[1:]: c.line_to(*q)
    c.stroke()
def poly(c, *p):
    c.move_to(*p[0])
    for q in p[1:]: c.line_to(*q)
    c.close_path()
def clear(c, f): c.set_operator(cairo.OPERATOR_CLEAR); f(); c.set_operator(cairo.OPERATOR_OVER)

def missions(c): c.arc(12, 12, 7.2, 0, 7); c.stroke(); lines(c, [(12, 2), (12, 7)], [(12, 17), (12, 22)], [(2, 12), (7, 12)], [(17, 12), (22, 12)]); c.arc(12, 12, 1.5, 0, 7); c.fill()
def student(c): c.arc(12, 8, 4.2, 0, 7); c.fill(); c.move_to(3.8, 21); c.curve_to(3.8, 16, 7.5, 14, 12, 14); c.curve_to(16.5, 14, 20.2, 16, 20.2, 21); c.close_path(); c.fill()
def controls(c):
    rnd(c, 2, 6.5, 20, 11.5, 5.4); c.fill()
    clear(c, lambda: (c.set_line_width(1.7), lines(c, [(8, 9.8), (8, 14.6)], [(5.6, 12.2), (10.4, 12.2)]), c.arc(15, 13.7, 1.15, 0, 7), c.fill(), c.arc(17.6, 10.8, 1.15, 0, 7), c.fill()))
def graphics(c): rnd(c, 2.6, 4, 18.8, 12.6, 1.8); c.stroke(); lines(c, [(8, 20.5), (16, 20.5)], [(12, 17), (12, 20)]); poly(c, (5.4, 14), (9.4, 8.6), (12.2, 12), (14.4, 9.8), (18.4, 14)); c.fill()
def quit_(c): c.arc(12, 13, 7.6, math.radians(-52), math.radians(232)); c.stroke(); lines(c, [(12, 3), (12, 11.5)])
def aim(c): c.arc(12, 12, 8.4, 0, 7); c.stroke(); c.arc(12, 12, 3.8, 0, 7); c.stroke(); c.arc(12, 12, 1.2, 0, 7); c.fill()
def back(c): lines(c, [(14.8, 5), (7.8, 12), (14.8, 19)])
def play(c): poly(c, (7, 4), (19.5, 12), (7, 20)); c.fill_preserve(); c.set_line_width(1.4); c.stroke()
def restart(c): c.arc(12, 12, 7.6, math.radians(-30), math.radians(262)); c.stroke(); poly(c, (20.8, 3.4), (20.6, 10.4), (14.6, 7.8)); c.fill()
def lock(c): rnd(c, 4.6, 10.4, 14.8, 10.6, 1.8); c.fill(); c.move_to(8, 10.4); c.line_to(8, 7.4); c.arc(12, 7.4, 4, math.pi, 0); c.line_to(16, 10.4); c.stroke()
def check(c): c.set_line_width(2.8); lines(c, [(4.6, 12.6), (9.8, 17.8), (19.6, 6.8)])
def health(c): rnd(c, 9, 3, 6, 18, 1); c.fill(); rnd(c, 3, 9, 18, 6, 1); c.fill()
def uav(c): poly(c, (12, 3), (13.6, 8.6), (22.6, 13), (22.6, 15), (13.4, 13.6), (13, 18), (16, 20.6), (12, 19.8), (8, 20.6), (11, 18), (10.6, 13.6), (1.4, 15), (1.4, 13), (10.4, 8.6)); c.fill()
def strike(c): poly(c, (12, 21.5), (8.6, 16.4), (8.6, 8.6), (5.6, 5.4), (5.6, 2.4), (9.6, 4.6), (14.4, 4.6), (18.4, 2.4), (18.4, 5.4), (15.4, 8.6), (15.4, 16.4)); c.fill()
def camera(c):
    rnd(c, 2.2, 7, 19.6, 13, 2); c.fill(); poly(c, (8, 7.4), (9.6, 4), (14.4, 4), (16, 7.4)); c.fill()
    clear(c, lambda: (c.arc(12, 13.4, 4.4, 0, 7), c.fill())); c.arc(12, 13.4, 2.5, 0, 7); c.fill()
def skull(c):
    c.arc(12, 10, 7.6, 0, 7); c.fill(); rnd(c, 8, 14, 8, 6.6, 1.2); c.fill()
    clear(c, lambda: (c.arc(9, 10.8, 1.9, 0, 7), c.fill(), c.arc(15, 10.8, 1.9, 0, 7), c.fill(), c.set_line_width(.9), lines(c, [(10.7, 17.4), (10.7, 20.6)], [(13.3, 17.4), (13.3, 20.6)])))
for n, f in dict(Missions=missions, Student=student, Controls=controls, Graphics=graphics, Quit=quit_, Aim=aim, Back=back, Play=play, Restart=restart, Lock=lock, Check=check,
                 Health=health, Uav=uav, Strike=strike, Camera=camera, Skull=skull).items(): icon(n, f)
icon("Rank", lambda c: (c.set_line_width(2.6), lines(c, [(4, 12), (12, 5), (20, 12)], [(4, 19), (12, 12), (20, 19)])))

# ------------------------------------------------------------------------------------------------ mission maps
D = json.load(open(os.path.join(ROOT, "Content", "LegonOps", "legon-campus.json")))
LM = {l["key"]: (l["x"], l["z"]) for l in D["landmarks"]}
MIS = [("balme", 120), ("greathall", 130), ("fairground", 130), ("workshop", 150), ("archway", 140), ("market", 130), ("oval", 170), ("gardens", 170)]
flat = lambda p: p if isinstance(p[0], (list, tuple)) else list(zip(p[::2], p[1::2]))
def mission(i, key, R, W=1024, H=512):
    cx, cz = LM[key]; k = W / (R * 4.6)
    s = cairo.ImageSurface(cairo.FORMAT_RGB24, W, H); c = cairo.Context(s)
    c.set_source_rgb(.050, .085, .165); c.paint()
    X = lambda p: (W / 2 + (p[0] - cx) * k, H / 2 + (p[1] - cz) * k)          # north up (z counts southwards in the data)
    def path(p):
        for j, q in enumerate(p): (c.line_to if j else c.move_to)(*X(q))
    for a in D["areas"]:
        path(flat(a["p"])); c.close_path(); c.set_source_rgb(.075, .150, .185) if a["k"] != "water" else c.set_source_rgb(.07, .20, .34); c.fill()
    c.set_line_join(cairo.LINE_JOIN_ROUND); c.set_line_cap(cairo.LINE_CAP_ROUND)
    for w, col in ((2.4, (.030, .055, .115)), (0, (.150, .200, .320))):
        for r in D["roads"]: path(flat(r["p"])); c.set_line_width((r["w"] + w) * k); c.set_source_rgb(*col); c.stroke()
    for b in D["buildings"]:
        p = flat(b["p"])
        c.save(); c.translate(3.5, 5); path(p); c.close_path(); c.set_source_rgba(0, 0, 0, .35); c.fill(); c.restore()
        path(p); c.close_path(); c.set_source_rgb(.44, .52, .68); c.fill_preserve(); c.set_line_width(1.6); c.set_source_rgb(.68, .75, .88); c.stroke()
    c.arc(W / 2, H / 2, R * k, 0, 7); c.set_source_rgba(1, .74, .24, .10); c.fill_preserve(); c.set_line_width(4); c.set_dash([14, 10]); c.set_source_rgba(1, .74, .24, .9); c.stroke(); c.set_dash([])
    c.arc(W / 2, H / 2, 13, 0, 7); c.set_source_rgb(1, .74, .24); c.fill_preserve(); c.set_line_width(5); c.set_source_rgb(.03, .05, .11); c.stroke()
    g = cairo.LinearGradient(0, H * .45, 0, H); g.add_color_stop_rgba(0, .012, .028, .085, 0); g.add_color_stop_rgba(1, .012, .028, .085, .9); c.set_source(g); c.paint()
    s.flush(); a = np.frombuffer(bytes(s.get_data()), np.uint8).reshape(H, W, 4)[..., 2::-1]
    Image.fromarray(a).resize((512, 256), Image.LANCZOS).save(os.path.join(UI, "T_LOMission%d.png" % (i + 1)))
for i, (key, R) in enumerate(MIS): mission(i, key, R)


# ------------------------------------------------------------------------------------------------ the whole campus, for the map (M) and the radar
def campus(N=4096):
    P = [q for b in D["buildings"] for q in flat(b["p"])] + list(LM.values())
    x0, x1, z0, z1 = min(p[0] for p in P), max(p[0] for p in P), min(p[1] for p in P), max(p[1] for p in P)
    cx, cz, half = round((x0 + x1) / 2), round((z0 + z1) / 2), math.ceil(max(x1 - x0, z1 - z0) / 2 * 1.06)
    print("CampusMap centre east %d, north %d, half %d  (the same numbers stand in LOHUD.cpp)" % (cx, -cz, half))
    k = N / (2 * half)
    s = cairo.ImageSurface(cairo.FORMAT_RGB24, N, N); c = cairo.Context(s)
    c.set_source_rgb(.050, .085, .165); c.paint(); c.set_line_join(cairo.LINE_JOIN_ROUND); c.set_line_cap(cairo.LINE_CAP_ROUND)
    X = lambda p: (N / 2 + (p[0] - cx) * k, N / 2 + (p[1] - cz) * k)
    def path(p):
        for j, q in enumerate(p): (c.line_to if j else c.move_to)(*X(q))
    for a in D["areas"]:
        path(flat(a["p"])); c.close_path(); c.set_source_rgb(*((.07, .20, .34) if a["k"] == "water" else (.075, .150, .185))); c.fill()
    for r in D["roads"]: path(flat(r["p"])); c.set_line_width(max(r["w"], 4) * k); c.set_source_rgb(.150, .200, .320); c.stroke()
    for b in D["buildings"]: path(flat(b["p"])); c.close_path(); c.set_source_rgb(.44, .52, .68); c.fill_preserve(); c.set_line_width(1.6); c.set_source_rgb(.70, .77, .90); c.stroke()
    s.flush(); a = np.frombuffer(bytes(s.get_data()), np.uint8).reshape(N, N, 4)[..., 2::-1]
    Image.fromarray(a).save(os.path.join(UI, "T_LOCampus.png"))
campus()
print("kit done")
