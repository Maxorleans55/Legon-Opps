"""
Legon Ops - builds the playable students in Blender and exports them for Unreal.

Headless:  blender --background --python make_student.py -- <guns_folder> <output_folder>
           (guns_folder = Content/LegonOps/Guns, only used for the preview pictures)

What it makes
- LegonStudent1..4.fbx: four adult university students (two men, two women) in everyday clothes with a chest rig,
  gloves, knee pads and a school backpack. Weights are blended at the joints. The rifle is NOT in the mesh: the game
  hangs the current weapon on the "gun" bone.
- Clips, in place: Idle, Walk, Strafe, Run, Crouch, CrouchWalk, Jump, Reload, Pistol, PistolReload, Death.
  Reload, Pistol and PistolReload are used by the game for the upper body only.
- LegonArms_Rifle / _Shotgun / _Pistol.fbx: first-person arms, in the weapon's own space (origin = weapon origin).
Characters face -Y in Blender, left is +X. Metres.
"""
import math
import os
import sys

import bpy
from mathutils import Euler, Matrix, Vector

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
GUNS = argv[0] if len(argv) > 0 else ""
OUT = argv[1] if len(argv) > 1 else bpy.path.abspath("//")
PREV = os.environ.get("LEGON_PREVIEW")
ONLY = os.environ.get("LEGON_ONLY")          # e.g. "1" to build one student while testing
FPS = 30
rad = math.radians

# University of Ghana navy, gold and white. No crest or logo: the university's name and logo are trademarks.
NAVY, NAVY_DARK = (0.010, 0.034, 0.135), (0.006, 0.014, 0.045)
GOLD, WHITE = (0.640, 0.340, 0.035), (0.680, 0.690, 0.700)
STONE = (0.360, 0.310, 0.220)
STUDENTS = [
    dict(sex="m", skin=(0.115, 0.050, 0.026), hair="fade", top=NAVY, trim=GOLD, legs=STONE, shoe=WHITE, bag=NAVY_DARK, bag2=GOLD, long=False),
    dict(sex="f", skin=(0.170, 0.075, 0.038), hair="braids", top=GOLD, trim=NAVY, legs=NAVY_DARK, shoe=WHITE, bag=NAVY, bag2=NAVY_DARK, long=True),
    dict(sex="m", skin=(0.075, 0.032, 0.018), hair="crop", top=WHITE, trim=NAVY, legs=NAVY, shoe=(0.055, 0.028, 0.014), bag=NAVY_DARK, bag2=GOLD, long=True, glasses=True),
    dict(sex="f", skin=(0.135, 0.060, 0.030), hair="bun", top=NAVY, trim=WHITE, legs=(0.030, 0.032, 0.040), shoe=GOLD, bag=GOLD, bag2=NAVY, long=False),
]

# (name, parent, head, tail). The rifle bone hangs from the spine so the chest can turn into the stance under it.
GUN = Vector((-0.10, -0.33, 1.27))
BONES = [
    ("root", None, (0, 0, 0), (0, 0.25, 0)),
    ("pelvis", "root", (0, 0, 0.95), (0, 0, 1.05)),
    ("spine", "pelvis", (0, 0, 1.05), (0, 0, 1.24)),
    ("chest", "spine", (0, 0, 1.24), (0, 0, 1.44)),
    ("neck", "chest", (0, 0, 1.46), (0, 0, 1.54)),
    ("head", "neck", (0, 0, 1.54), (0, 0, 1.78)),
]
for _s, _n in ((1, "l"), (-1, "r")):
    BONES += [
        ("clavicle_" + _n, "chest", (0.03 * _s, 0, 1.41), (0.17 * _s, 0, 1.41)),
        ("upperarm_" + _n, "clavicle_" + _n, (0.185 * _s, 0, 1.40), (0.187 * _s, 0.016, 1.12)),   # a slight bend, so IK knows which way
        ("lowerarm_" + _n, "upperarm_" + _n, (0.187 * _s, 0.016, 1.12), (0.185 * _s, 0, 0.87)),
        ("hand_" + _n, "lowerarm_" + _n, (0.185 * _s, 0, 0.87), (0.185 * _s, 0, 0.77)),
        ("thigh_" + _n, "pelvis", (0.095 * _s, 0, 0.93), (0.095 * _s, -0.018, 0.51)),
        ("calf_" + _n, "thigh_" + _n, (0.095 * _s, -0.018, 0.51), (0.095 * _s, 0, 0.09)),
        ("foot_" + _n, "calf_" + _n, (0.095 * _s, 0, 0.09), (0.095 * _s, -0.15, 0.03)),
    ]
BONES.append(("gun", "spine", tuple(GUN), tuple(GUN + Vector((0, -0.2, 0)))))
ORDER = [b[0] for b in BONES]


class Mesh:
    """Collects parts: vertices with bone weights, faces with a material, smooth or flat."""

    def __init__(self):
        self.v, self.w, self.f, self.m, self.s = [], [], [], [], []

    def add(self, vs, ws, fs, mat, smooth=True):
        b = len(self.v)
        self.v += [tuple(p) for p in vs]
        self.w += ws if isinstance(ws, list) else [ws] * len(vs)
        for f in fs:
            self.f.append([b + i for i in f])
            self.m.append(mat)
            self.s.append(smooth)

    def loft(self, rings, mat, sides=14, sq=1.0, smooth=True, caps=True):
        """rings: (centre, rx, ry, weights[, u axis, v axis]); sq < 1 makes the section squarer."""
        vs, ws = [], []
        for r in rings:
            c, rx, ry, w = Vector(r[0]), r[1], r[2], r[3]
            u = Vector(r[4]) if len(r) > 4 else Vector((1, 0, 0))
            v = Vector(r[5]) if len(r) > 5 else Vector((0, 1, 0))
            for i in range(sides):
                a = 2 * math.pi * i / sides
                ca, sa = math.cos(a), math.sin(a)
                x = math.copysign(abs(ca) ** sq, ca) * rx
                y = math.copysign(abs(sa) ** sq, sa) * ry
                vs.append(c + u * x + v * y)
                ws.append(w)
        n = len(rings)
        fs = [[j * sides + i, j * sides + (i + 1) % sides, (j + 1) * sides + (i + 1) % sides, (j + 1) * sides + i]
              for j in range(n - 1) for i in range(sides)]
        if caps:
            fs.append(list(range(sides - 1, -1, -1)))
            fs.append([(n - 1) * sides + i for i in range(sides)])
        self.add(vs, ws, fs, mat, smooth)

    def tube(self, pts, radii, w, mat, sides=8, smooth=True):
        """A tube through points with rounded ends."""
        pts = [Vector(p) for p in pts]
        rings = []
        for i, p in enumerate(pts):
            d = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized()
            ref = Vector((0, 0, 1)) if abs(d.z) < 0.9 else Vector((0, 1, 0))
            u = d.cross(ref).normalized()
            v = d.cross(u).normalized()
            ww = w[i] if isinstance(w, list) else w
            if i == 0:
                rings.append((p - d * radii[0] * 0.6, radii[0] * 0.55, radii[0] * 0.55, ww, u, v))
            rings.append((p, radii[i], radii[i], ww, u, v))
            if i == len(pts) - 1:
                rings.append((p + d * radii[i] * 0.6, radii[i] * 0.55, radii[i] * 0.55, ww, u, v))
        self.loft(rings, mat, sides, smooth=smooth)

    def ball(self, c, r, w, mat, sides=12, rows=8, keep=None, smooth=True):
        """An ellipsoid; keep(point) can leave faces out (hairlines)."""
        c = Vector(c)
        vs = []
        for j in range(rows + 1):
            t = math.pi * j / rows - math.pi / 2
            for i in range(sides):
                a = 2 * math.pi * i / sides
                vs.append(c + Vector((r[0] * math.cos(t) * math.cos(a), r[1] * math.cos(t) * math.sin(a), r[2] * math.sin(t))))
        fs = []
        for j in range(rows):
            for i in range(sides):
                f = [j * sides + i, j * sides + (i + 1) % sides, (j + 1) * sides + (i + 1) % sides, (j + 1) * sides + i]
                mid = sum((vs[k] for k in f), Vector()) / 4
                if keep is None or keep(mid):
                    fs.append(f)
        self.add(vs, w, fs, mat, smooth)

    def box(self, c, size, w, mat, bevel=0.25, rot=None):
        """A box with chamfered edges all round."""
        c = Vector(c)
        h = [s / 2 for s in size]
        b = min(h) * bevel
        rot = Euler([rad(a) for a in rot]).to_matrix() if rot else Matrix.Identity(3)
        vs = []
        for z, k in ((-h[2], b), (-h[2] + b, 0), (h[2] - b, 0), (h[2], b)):
            x, y = h[0] - k, h[1] - k
            for px, py in ((x - b, -y), (x, -y + b), (x, y - b), (x - b, y), (-x + b, y), (-x, y - b), (-x, -y + b), (-x + b, -y)):
                vs.append(c + rot @ Vector((px, py, z)))
        fs = [[j * 8 + i, j * 8 + (i + 1) % 8, (j + 1) * 8 + (i + 1) % 8, (j + 1) * 8 + i] for j in range(3) for i in range(8)]
        fs += [list(range(7, -1, -1)), [24 + i for i in range(8)]]
        self.add(vs, w, fs, mat, False)

    def to_object(self, name, materials):
        me = bpy.data.meshes.new(name)
        me.from_pydata(self.v, [], self.f)
        used = [k for k in materials if k in set(self.m)]
        for k in used:
            me.materials.append(materials[k])
        for p, m, s in zip(me.polygons, self.m, self.s):
            p.material_index = used.index(m)
            p.use_smooth = s
        me.validate()
        ob = bpy.data.objects.new(name, me)
        bpy.context.scene.collection.objects.link(ob)
        return ob


def material(name, rgb, rough=0.8):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n = m.node_tree.nodes.get("Principled BSDF")
    n.inputs["Base Color"].default_value = (*rgb, 1)
    n.inputs["Roughness"].default_value = rough
    m.diffuse_color = (*rgb, 1)
    return m


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.fps = FPS
    s.unit_settings.system = "METRIC"
    return s


def dim(c, k):
    return tuple(x * k for x in c)


# ------------------------------------------------------------------------------------------------ the body
def build_body(p):
    f = p["sex"] == "f"
    M = Mesh()
    B = lambda **k: k
    # trousers: hips, then each leg as one tube with the knee weights blended
    hip = 1.05 if f else 1.0
    M.loft([((0, 0, 0.86), 0.150 * hip, 0.105, B(pelvis=1)), ((0, 0.004, 0.93), 0.172 * hip, 0.118, B(pelvis=1)),
            ((0, 0, 1.00), 0.158, 0.108, B(pelvis=1)), ((0, 0, 1.06), 0.146 if f else 0.154, 0.100, B(pelvis=0.6, spine=0.4))],
           "legs", 16, 0.88)
    for s, n in ((1, "l"), (-1, "r")):
        x = 0.090 * s
        P, T, C, F = "pelvis", "thigh_" + n, "calf_" + n, "foot_" + n
        M.loft([((x, 0, 0.92), 0.080, 0.098, {P: 0.5, T: 0.5}), ((x, 0, 0.84), 0.086, 0.098, {T: 1}),
                ((x, -0.002, 0.70), 0.076, 0.086, {T: 1}), ((x, -0.004, 0.57), 0.063, 0.069, {T: 0.9, C: 0.1}),
                ((x, -0.004, 0.51), 0.059, 0.066, {T: 0.5, C: 0.5}), ((x, 0.002, 0.45), 0.057, 0.063, {T: 0.1, C: 0.9}),
                ((x, 0.010, 0.36), 0.057, 0.064, {C: 1}), ((x, 0.004, 0.20), 0.047, 0.052, {C: 1}),
                ((x, 0, 0.105), 0.050, 0.055, {C: 0.8, F: 0.2})], "legs", 14, 0.95)
        M.box((x, -0.068, 0.505), (0.088, 0.030, 0.115), {T: 0.5, C: 0.5}, "gear", 0.6)       # knee pad
        M.loft([((x, 0, 0.545), 0.062, 0.069, {T: 0.7, C: 0.3}), ((x, 0, 0.53), 0.063, 0.070, {T: 0.6, C: 0.4})], "gear", 14)
        # shoe: lofted front to back, on a flat sole
        U, V = (1, 0, 0), (0, 0, 1)
        M.loft([((x, 0.082, 0.050), 0.026, 0.026, {F: 1}, U, V), ((x, 0.070, 0.062), 0.038, 0.046, {F: 1}, U, V),
                ((x, 0.020, 0.074), 0.043, 0.060, {F: 1}, U, V), ((x, -0.040, 0.064), 0.045, 0.050, {F: 1}, U, V),
                ((x, -0.110, 0.047), 0.049, 0.032, {F: 1}, U, V), ((x, -0.160, 0.040), 0.040, 0.023, {F: 1}, U, V),
                ((x, -0.180, 0.036), 0.022, 0.014, {F: 1}, U, V)], "shoe", 14, 0.85)
        M.loft([((x, 0.088, 0.014), 0.028, 0.014, {F: 1}, U, V), ((x, 0.055, 0.014), 0.042, 0.015, {F: 1}, U, V),
                ((x, -0.040, 0.014), 0.046, 0.015, {F: 1}, U, V), ((x, -0.120, 0.014), 0.052, 0.015, {F: 1}, U, V),
                ((x, -0.165, 0.016), 0.042, 0.014, {F: 1}, U, V), ((x, -0.188, 0.018), 0.022, 0.012, {F: 1}, U, V)], "sole", 14, 0.7)

    # top: one tube from the hem to the collar, weights blended up the back
    w, d = (0.90, 0.93) if f else (1.0, 1.0)
    M.loft([((0, 0, 0.955), 0.176 * (1.0 if f else 0.98), 0.124, {"pelvis": 1}), ((0, 0, 1.02), 0.166, 0.118, {"pelvis": 0.7, "spine": 0.3}),
            ((0, 0, 1.10), 0.158 * w, 0.112 * d, {"pelvis": 0.2, "spine": 0.8}), ((0, 0, 1.19), 0.166 * w, 0.114 * d, {"spine": 0.6, "chest": 0.4}),
            ((0, -0.004 if not f else -0.012, 1.29), 0.182 * w, 0.122 if not f else 0.128, {"chest": 1}), ((0, 0, 1.37), 0.190 * w, 0.114, {"chest": 1}),
            ((0, 0.004, 1.425), 0.158 * w, 0.090, {"chest": 1}), ((0, 0.006, 1.462), 0.086, 0.068, {"chest": 0.8, "neck": 0.2}),
            ((0, 0.004, 1.482), 0.064, 0.060, {"chest": 0.6, "neck": 0.4})], "top", 18, 0.86)
    # trim in the second colour: collar and hem (and sleeve ends, below)
    M.loft([((0, 0.006, 1.459), 0.092, 0.073, {"chest": 0.8, "neck": 0.2}), ((0, 0.004, 1.486), 0.066, 0.062, {"chest": 0.6, "neck": 0.4})], "top2", 18, 0.9)
    M.loft([((0, 0, 0.951), 0.179 * (1.0 if f else 0.98), 0.127, {"pelvis": 1}), ((0, 0, 0.972), 0.177 * (1.0 if f else 0.98), 0.126, {"pelvis": 0.95, "spine": 0.05})], "top2", 18, 0.86)
    # hood, shirt collar and tie
    if p["hair"] == "braids":
        M.ball((0, 0.075, 1.440), (0.105, 0.055, 0.060), {"chest": 1}, "top", 14, 8)
    if p.get("glasses"):
        M.loft([((0, 0.004, 1.470), 0.074, 0.070, {"chest": 0.6, "neck": 0.4}), ((0, 0.004, 1.500), 0.066, 0.062, {"chest": 0.4, "neck": 0.6})], "top", 16)
        M.box((0, -0.080, 1.446), (0.034, 0.022, 0.030), {"chest": 0.8, "neck": 0.2}, "top2", 0.4, (-35, 0, 0))
        M.box((0, -0.121, 1.355), (0.046, 0.012, 0.150), {"chest": 1}, "top2", 0.4, (-8, 0, 0))

    # arms with the elbow blended; sleeves long or to the middle of the upper arm
    for s, n in ((1, "l"), (-1, "r")):
        x = 0.185 * s
        CL, U1, L1, H = "clavicle_" + n, "upperarm_" + n, "lowerarm_" + n, "hand_" + n
        k = 0.88 if f else 1.0
        arm = [((x - 0.035 * s, 0, 1.425), 0.040 * k, 0.050 * k, {CL: 0.6, U1: 0.4}), ((x + 0.002 * s, 0, 1.405), 0.056 * k, 0.060 * k, {CL: 0.2, U1: 0.8}),
               ((x + 0.006 * s, 0, 1.34), 0.054 * k, 0.058 * k, {U1: 1}), ((x + 0.004 * s, 0, 1.24), 0.048 * k, 0.051 * k, {U1: 1}),
               ((x, 0, 1.165), 0.042 * k, 0.045 * k, {U1: 0.85, L1: 0.15}), ((x, 0.002, 1.12), 0.039 * k, 0.043 * k, {U1: 0.5, L1: 0.5}),
               ((x, 0, 1.075), 0.041 * k, 0.043 * k, {U1: 0.15, L1: 0.85}), ((x, 0, 1.01), 0.038 * k, 0.041 * k, {L1: 1}),
               ((x, 0, 0.92), 0.029 * k, 0.032 * k, {L1: 1}), ((x, 0, 0.865), 0.026 * k, 0.029 * k, {L1: 0.6, H: 0.4})]
        if p["long"]:
            sl = [(c, rx + 0.005, ry + 0.005, wt) for c, rx, ry, wt in arm[:-1]] + [((x, 0, 0.895), 0.036, 0.038, {L1: 1})]
            M.loft(sl, "top", 14)
            M.loft(arm[-2:], "skin", 14)
            M.loft([((x, 0, 0.915), 0.0375, 0.0395, {L1: 1}), ((x, 0, 0.892), 0.0375, 0.0395, {L1: 1})], "top2", 14)
        else:
            M.loft(arm, "skin", 14)
            M.loft([(c, rx + 0.007, ry + 0.008, wt) for c, rx, ry, wt in arm[:3]] + [((x + 0.005 * s, 0, 1.235), 0.062, 0.066, {U1: 1})], "top", 14)
            M.loft([((x + 0.005 * s, 0, 1.250), 0.0633, 0.0673, {U1: 1}), ((x + 0.005 * s, 0, 1.232), 0.0635, 0.0675, {U1: 1})], "top2", 14)
        M.box((x + 0.002 * s, 0.040, 1.12), (0.066, 0.034, 0.10), {U1: 0.5, L1: 0.5}, "gear", 0.6)    # elbow pad
        # fingerless gloves: the palm faces the body and the fingers curl towards it
        i = -s
        M.loft([((x, 0, 0.880), 0.028, 0.033, {H: 0.7, L1: 0.3}), ((x, -0.002, 0.845), 0.020, 0.040, {H: 1}),
                ((x, -0.002, 0.800), 0.018, 0.044, {H: 1}), ((x, 0, 0.780), 0.015, 0.041, {H: 1})], "glove", 12, 0.8)
        for q, fy in enumerate((-0.032, -0.011, 0.010, 0.030)):
            ln = (0.030, 0.034, 0.032, 0.026)[q]
            a = Vector((x, fy, 0.784))
            b = a + Vector((i * 0.010, 0, -ln))
            c = b + Vector((i * 0.026, 0, -0.006))
            e = c + Vector((i * 0.016, 0, 0.020))
            M.tube([a, b], [0.0100, 0.0098], {H: 1}, "glove", 7)
            M.tube([b, c, e], [0.0092, 0.0088, 0.0076], {H: 1}, "skin", 7)
        M.tube([(x + i * 0.004, -0.034, 0.842), (x + i * 0.018, -0.052, 0.812), (x + i * 0.032, -0.050, 0.786)], [0.0125, 0.0108, 0.0086], {H: 1}, "skin", 7)

    # chest rig, belt, holster
    for z, h in ((1.245, 0.10),):
        M.loft([((0, 0, z - h / 2), 0.176 * w, 0.128, {"chest": 0.6, "spine": 0.4}), ((0, -0.002, z + h / 2), 0.187 * w, 0.134, {"chest": 1})], "rig", 18, 0.86)
    for x in (-0.108, -0.036, 0.036, 0.108):
        y = -0.146 + abs(x) * 0.12
        M.box((x, y, 1.225), (0.064, 0.042, 0.125), {"chest": 0.8, "spine": 0.2}, "rig", 0.35)
        M.box((x, y - 0.006, 1.272), (0.060, 0.040, 0.040), {"chest": 0.9, "spine": 0.1}, "rig2", 0.35)
    M.loft([((0, 0, 0.985), 0.178, 0.127, {"pelvis": 1}), ((0, 0, 1.020), 0.173, 0.124, {"pelvis": 0.8, "spine": 0.2})], "gear", 18, 0.88)
    M.box((-0.182, 0.0, 0.905), (0.040, 0.075, 0.150), {"pelvis": 0.4, "thigh_r": 0.6}, "gear", 0.4)
    # school backpack: body, front pocket, top roll, straps that follow the shoulders
    M.box((0, 0.185, 1.245), (0.285, 0.130, 0.380), {"chest": 1}, "bag", 0.55)
    M.box((0, 0.262, 1.165), (0.225, 0.045, 0.180), {"chest": 1}, "bag2", 0.55)
    M.box((0, 0.258, 1.345), (0.180, 0.030, 0.090), {"chest": 1}, "bag2", 0.55)
    M.tube([(-0.05, 0.19, 1.435), (-0.03, 0.19, 1.465), (0.03, 0.19, 1.465), (0.05, 0.19, 1.435)], [0.008] * 4, {"chest": 1}, "bag2", 6)
    for s in (1, -1):
        x = 0.094 * s
        path = [(x, 0.125, 1.41), (x, 0.060, 1.462), (x, 0.0, 1.466), (x, -0.062, 1.430), (x * 1.04, -0.112, 1.360), (x * 1.08, -0.128, 1.290)]
        rings = []
        for i, q in enumerate(path):
            t = (Vector(path[min(i + 1, 5)]) - Vector(path[max(i - 1, 0)])).normalized()
            rings.append((q, 0.026, 0.008, {"chest": 1}, (1, 0, 0), t.cross(Vector((1, 0, 0)))))
        M.loft(rings, "bag2", 10, 0.6)

    build_head(M, p)
    return M


def build_head(M, p):
    first = len(M.v)
    head_parts(M, p)
    for i in range(first, len(M.v)):          # a slightly shorter neck
        x, y, z = M.v[i]
        M.v[i] = (x, y, z - 0.024 * min(1.0, max(0.0, (z - 1.46) / 0.09)))


def head_parts(M, p):
    f = p["sex"] == "f"
    H, N = {"head": 1}, {"neck": 1}
    k = 0.90 if f else 1.0
    M.loft([((0, 0.006, 1.45), 0.060 * k, 0.060 * k, {"chest": 0.5, "neck": 0.5}), ((0, 0.004, 1.50), 0.052 * k, 0.055 * k, N),
            ((0, 0.004, 1.56), 0.050 * k, 0.056 * k, {"neck": 0.5, "head": 0.5}), ((0, 0.008, 1.60), 0.050 * k, 0.056 * k, H)], "skin", 14)
    # skull from chin to crown: (z, half width, front y, back y)
    j = 0.94 if f else 1.0
    prof = [(1.545, 0.020 * j, -0.088, -0.040), (1.552, 0.037 * j, -0.099, -0.010), (1.572, 0.052 * j, -0.104, 0.035), (1.600, 0.063 * j, -0.103, 0.070),
            (1.632, 0.069, -0.101, 0.090), (1.665, 0.073, -0.099, 0.101), (1.700, 0.076, -0.101, 0.105), (1.733, 0.073, -0.094, 0.099),
            (1.760, 0.060, -0.073, 0.081), (1.777, 0.038, -0.044, 0.052), (1.783, 0.014, -0.014, 0.020)]
    M.loft([((0, (a + b) / 2, z), w, (b - a) / 2, H) for z, w, a, b in prof], "skin", 20, 0.94)
    # face
    M.loft([((0, -0.098, 1.674), 0.007, 0.008, H), ((0, -0.106, 1.650), 0.009, 0.011, H), ((0, -0.111, 1.634), 0.017, 0.013, H), ((0, -0.105, 1.624), 0.013, 0.009, H)], "skin", 10)
    lip = "lip"
    M.ball((0, -0.1025, 1.6015), (0.0235, 0.0075, 0.0052), H, lip, 12, 6)
    M.ball((0, -0.1020, 1.5925), (0.0200, 0.0080, 0.0062), H, lip, 12, 6)
    for s in (1, -1):
        M.ball((0.031 * s, -0.0930, 1.668), (0.0150, 0.0085, 0.0074), H, "eye", 12, 8)
        M.ball((0.0305 * s, -0.1000, 1.668), (0.0066, 0.0030, 0.0068), H, "dark", 10, 6)
        M.box((0.0320 * s, -0.0985, 1.6765), (0.034, 0.010, 0.0045), H, "skin", 0.6, (0, 5 * s, -14 * -s))       # upper lid
        M.box((0.0330 * s, -0.0990, 1.690), (0.037, 0.008, 0.0060 if not f else 0.0042), H, "hair", 0.6, (0, -5 * s, 14 * s))
        M.ball((0.077 * s, 0.006, 1.655), (0.009, 0.020, 0.030), H, "skin", 10, 8)
    hair = p["hair"]

    def cap(grow, line, nape, side, sides=40, steps=30):
        """A hair shell that follows the skull: front hairline, nape and temple heights."""
        def at(z):
            for (z0, w0, a0, b0), (z1, w1, a1, b1) in zip(prof, prof[1:]):
                if z <= z1:
                    t = max(0.0, (z - z0) / (z1 - z0))
                    return w0 + (w1 - w0) * t, a0 + (a1 - a0) * t, b0 + (b1 - b0) * t
            return prof[-1][1:]
        z0 = min(nape, side) - 0.02
        vs, n = [], 0
        for j in range(steps + 1):
            z = z0 + (1.783 - z0) * math.sin(math.pi / 2 * j / steps)
            w, y0, y1 = at(z)
            lift = grow * (1.0 if z < 1.70 else 1.0 + 0.4 * (z - 1.70) / 0.083)
            for i in range(sides):
                a = 2 * math.pi * i / sides
                ca, sa = math.cos(a), math.sin(a)
                vs.append(Vector((math.copysign(abs(ca) ** 0.94, ca) * (w + lift), (y0 + y1) / 2 + math.copysign(abs(sa) ** 0.94, sa) * ((y1 - y0) / 2 + lift),
                                  z + (lift if z > 1.75 else lift * max(0.0, (z - 1.70) / 0.05)))))
            n += 1
        fs = []
        for j in range(n - 1):
            for i in range(sides):
                f_ = [j * sides + i, j * sides + (i + 1) % sides, (j + 1) * sides + (i + 1) % sides, (j + 1) * sides + i]
                q = sum((vs[k_] for k_ in f_), Vector()) / 4
                t = min(1.0, max(0.0, (q.y + 0.062) / 0.03))            # forehead to temple
                u = min(1.0, max(0.0, (q.y - 0.015) / 0.035))           # behind the ear down to the nape
                low = line + (side - line) * t if q.y < 0.015 else side + (nape - side) * u
                if q.z > low:
                    fs.append(f_)
        fs.append([(n - 1) * sides + i for i in range(sides)])
        M.add(vs, H, fs, "hair", True)

    if hair == "fade":
        cap(0.0035, 1.727, 1.615, 1.668)
    elif hair == "crop":
        cap(0.008, 1.724, 1.612, 1.662)
        # short beard along the jaw
        M.loft([((0, (a + b) / 2 - 0.001, z), w + 0.003, (b - a) / 2 + 0.002, H) for z, w, a, b in prof[:3]], "hair", 20, 0.94)
    elif hair == "braids":
        cap(0.010, 1.728, 1.600, 1.655)
        for r, (n, y, z0, ln) in enumerate(((9, 0.105, 1.66, 0.24), (8, 0.088, 1.70, 0.21))):
            for i in range(n):
                a = (i / (n - 1) - 0.5) * 2.5
                x = math.sin(a) * 0.088
                yy = 0.012 + math.cos(a) * (y - 0.012)
                pts = [(x, yy, z0), (x * 1.06, yy + 0.014, z0 - ln * 0.35), (x * 1.08, yy + 0.016, z0 - ln * 0.7), (x * 1.05, yy + 0.010, z0 - ln)]
                M.tube(pts, [0.0100, 0.0095, 0.0085, 0.0060], H, "hair", 6)
        M.tube([(0.066, 0.10, 1.60), (0, 0.128, 1.595), (-0.066, 0.10, 1.60)], [0.007] * 3, H, "top", 6)
    elif hair == "bun":
        cap(0.006, 1.730, 1.612, 1.660)
        M.ball((0, 0.045, 1.812), (0.050, 0.050, 0.043), H, "hair", 16, 12)
        M.loft([((0, 0.040, 1.772), 0.034, 0.034, H), ((0, 0.042, 1.786), 0.032, 0.032, H)], "top", 14)
    if p.get("glasses"):
        for s in (1, -1):
            pts = [(0.032 * s + 0.021 * math.cos(a), -0.1085 + 0.008 * abs(math.cos(a)) * (1 if math.cos(a) * s > 0 else 0), 1.667 + 0.017 * math.sin(a))
                   for a in [2 * math.pi * i / 14 for i in range(15)]]
            M.tube(pts, [0.0021] * 15, H, "dark", 5)
            M.tube([(0.053 * s, -0.099, 1.670), (0.079 * s, -0.060, 1.671), (0.082 * s, 0.010, 1.668)], [0.0021] * 3, H, "dark", 5)
        M.tube([(-0.011, -0.1125, 1.670), (0.011, -0.1125, 1.670)], [0.0021] * 2, H, "dark", 5)


def materials_for(p, n):
    t = "M_Student%d_" % n
    return {
        "skin": material(t + "Skin", p["skin"], 0.55), "lip": material(t + "Lips", (p["skin"][0] * 1.15, p["skin"][1] * 0.85, p["skin"][2] * 0.95), 0.5),
        "hair": material(t + "Hair", (0.010, 0.008, 0.007), 0.75), "eye": material(t + "Eye", (0.72, 0.70, 0.66), 0.3),
        "dark": material(t + "Dark", (0.012, 0.009, 0.008), 0.3), "top": material(t + "Top", p["top"], 0.9),
        "top2": material(t + "TopTrim", p["trim"], 0.9), "legs": material(t + "Trousers", p["legs"], 0.9),
        "shoe": material(t + "Shoes", p["shoe"], 0.7), "sole": material(t + "Soles", (0.55, 0.54, 0.50), 0.8),
        "glove": material(t + "Gloves", (0.035, 0.035, 0.038)), "gear": material(t + "Gear", (0.030, 0.031, 0.033)),
        "rig": material(t + "Rig", (0.185, 0.150, 0.085), 0.9), "rig2": material(t + "RigFlaps", (0.135, 0.108, 0.060), 0.9),
        "bag": material(t + "Bag", p["bag"], 0.85), "bag2": material(t + "BagTrim", p["bag2"], 0.85),
    }


# ------------------------------------------------------------------------------------------------ rig and clips
class Rig:
    def __init__(self, scene):
        self.scene = scene
        data = bpy.data.armatures.new("StudentRig")
        self.ob = bpy.data.objects.new("Armature", data)
        scene.collection.objects.link(self.ob)
        bpy.context.view_layer.objects.active = self.ob
        bpy.ops.object.mode_set(mode="EDIT")
        for name, parent, head, tail in BONES:
            b = data.edit_bones.new(name)
            b.head, b.tail, b.roll = Vector(head), Vector(tail), 0.0
            if parent:
                b.parent = data.edit_bones[parent]
        bpy.ops.object.mode_set(mode="OBJECT")
        self.pb = self.ob.pose.bones
        for b in self.pb:
            b.rotation_mode = "QUATERNION"
        bpy.context.view_layer.update()
        g = GUN
        e = self.empty
        # wrists, relative to the weapon origin (the grip). The support hand holds the handguard or the pistol grip.
        self.hands = {
            "rifle": (e("R1", g + Vector((-0.020, 0.075, -0.012)), "gun"), e("L1", g + Vector((0.052, -0.165, 0.018)), "gun")),
            "pistol": (e("R2", g + Vector((-0.022, 0.075, -0.010)), "gun"), e("L2", g + Vector((0.050, 0.055, -0.030)), "gun")),
        }
        self.pole = (e("PR", Vector((-0.60, 0.05, 0.75)), "spine"), e("PL", Vector((0.42, -0.10, 0.60)), "spine"))
        self.feet = (e("FL", Vector((0.095, 0, 0.09))), e("FR", Vector((-0.095, 0, 0.09))))
        self.knees = (e("KL", Vector((0.13, -1.2, 0.5))), e("KR", Vector((-0.13, -1.2, 0.5))))
        self.ik = [self.add_ik("lowerarm_r", self.pole[0]), self.add_ik("lowerarm_l", self.pole[1]),
                   self.add_ik("calf_l", self.knees[0]), self.add_ik("calf_r", self.knees[1])]
        self.ik[2].target, self.ik[3].target = self.feet
        self.hold("rifle")
        self.actions = []

    def empty(self, name, loc, bone=None):
        o = bpy.data.objects.new(name, None)
        self.scene.collection.objects.link(o)
        o.location = loc
        if bone:
            o.parent, o.parent_type, o.parent_bone = self.ob, "BONE", bone
            bpy.context.view_layer.update()
            o.matrix_world = Matrix.Translation(loc)
        return o

    def add_ik(self, bone, pole):
        c = self.pb[bone].constraints.new("IK")
        c.pole_target, c.pole_angle, c.chain_count = pole, rad(90 if "arm" in bone else -90), 2
        return c

    def hold(self, kind):
        self.kind = kind
        self.ik[0].target, self.ik[1].target = self.hands[kind]

    def key(self, bone, frame, rot=(0, 0, 0), loc=(0, 0, 0)):
        """Rotation (degrees) and offset (m) about the character's own axes: +X leans forward, +Z turns left."""
        b = self.pb[bone]
        R = self.ob.data.bones[bone].matrix_local.to_3x3()
        q = Euler([rad(a) for a in rot]).to_matrix()
        b.rotation_quaternion = (R.inverted() @ q @ R).to_quaternion()
        b.location = R.inverted() @ Vector(loc)
        b.keyframe_insert("rotation_quaternion", frame=frame)
        b.keyframe_insert("location", frame=frame)

    def foot(self, i, frame, loc, pitch=0):
        self.feet[i].location = loc
        self.feet[i].keyframe_insert("location", frame=frame)
        self.key(("foot_l", "foot_r")[i], frame, (pitch, 0, 0))

    def upper(self, f, breathe=0.0, gun=(0, 0, 0), gun_rot=(0, 0, 0), lean=0, twist=0, left_roll=None):
        """The upper body holding the weapon: chest turned into the stance, eyes along the sights."""
        rifle = self.kind == "rifle"
        turn = -30 if rifle else -6
        base = Vector((0.005, 0.0, 0.055)) if rifle else Vector((0.085, -0.115, 0.115))
        self.key("chest", f, (4 + breathe, 0, turn + twist))
        self.key("clavicle_l", f, (0, 0, -14 if rifle else -16))
        self.key("clavicle_r", f, (0, 0, -4 if rifle else 14))
        self.key("neck", f, (6 if rifle else 2, 0, -turn * 0.5 - twist))
        self.key("head", f, (5 - lean - breathe if rifle else -lean, -9 if rifle else 0, -turn * 0.5 + (3 if rifle else 0)))
        self.key("gun", f, gun_rot, base + Vector(gun))
        self.key("hand_r", f, (8, 0, 0))
        self.key("hand_l", f, (0, 0, 0) if left_roll is None else left_roll)

    def clear(self):
        for o in (self.ob,) + self.feet + self.hands["rifle"] + self.hands["pistol"]:
            o.animation_data_clear()
        for b in self.pb:
            b.location, b.rotation_quaternion = Vector(), (1, 0, 0, 0)
        self.feet[0].location, self.feet[1].location = (0.095, 0, 0.09), (-0.095, 0, 0.09)

    def bake(self, name, frames):
        """Samples the pose (with IK) every frame and stores plain keys."""
        out = []
        for f in range(frames + 1):
            self.scene.frame_set(f)
            bpy.context.view_layer.update()
            out.append({b: self.pb[b].matrix.copy() for b in ORDER})
        self.clear()
        act = bpy.data.actions.new(name)
        act.use_fake_user = True
        self.ob.animation_data_create()
        self.ob.animation_data.action = act
        rest = {b: self.ob.data.bones[b].matrix_local for b in ORDER}
        parent = {b[0]: b[1] for b in BONES}
        for c in self.ik:
            c.mute = True
        last = {}
        for f, m in enumerate(out):
            for b in ORDER:
                p = parent[b]
                loc = (rest[b].inverted() @ m[b]) if not p else (rest[p].inverted() @ rest[b]).inverted() @ (m[p].inverted() @ m[b])
                q = loc.to_quaternion()
                if b in last and last[b].dot(q) < 0:
                    q.negate()
                last[b] = q
                self.pb[b].location, self.pb[b].rotation_quaternion = loc.to_translation(), q
                self.pb[b].keyframe_insert("location", frame=f)
                self.pb[b].keyframe_insert("rotation_quaternion", frame=f)
        for c in self.ik:
            c.mute = False
        self.ob.animation_data.action = None
        for b in self.pb:
            b.location, b.rotation_quaternion = Vector(), (1, 0, 0, 0)
        self.actions.append(act)


def cyc(t, ph, stride, lift):
    """A foot path: slides back on the ground for half the cycle, swings forward in the air for the other half."""
    u = ((t + ph) / (2 * math.pi)) % 1.0
    if u < 0.5:
        return -stride + 4 * stride * u, 0.0            # on the ground, front (-Y) to back (+Y)
    v = (u - 0.5) * 2
    return stride * math.cos(math.pi * v), math.sin(math.pi * v) * lift


def make_clips(R):
    # ---- standing, breathing
    R.clear(); R.hold("rifle")
    for f in (0, 30, 60):
        b = 1.0 if f == 30 else 0.0
        R.key("pelvis", f, (0, 0, -12), (0, 0, -0.030 - 0.004 * b))
        R.key("spine", f, (4, 0, 12))
        R.upper(f, b, (0, 0, 0.003 * b), lean=4)
        R.foot(0, f, (0.115, -0.13, 0.09)); R.foot(1, f, (-0.125, 0.12, 0.09))
    R.bake("Idle", 60)

    # ---- walk, strafe and run
    for name, N, stride, lift, lean, drop, side in (("Walk", 26, 0.27, 0.10, 5, -0.045, False), ("Strafe", 24, 0.20, 0.08, 4, -0.060, True),
                                                     ("Run", 18, 0.44, 0.24, 14, -0.075, False), ("CrouchWalk", 30, 0.20, 0.07, 16, -0.330, False)):
        R.clear()
        for f in range(N + 1):
            t = 2 * math.pi * f / N
            for i, x, ph in ((0, 0.10, 0.0), (1, -0.10, math.pi)):
                a, z = cyc(t, ph, stride, lift)
                loc = (x + a, 0.05 * (1 if i else -1), 0.09 + z) if side else (x, a, 0.09 + z)
                back = max(0.0, a / stride)
                R.foot(i, f, loc, 0 if side else 28 * back * (0.4 + z / lift))
            bob = math.cos(2 * t)
            sw = math.cos(t)
            R.key("pelvis", f, (0, 0, 6 * sw if not side else -8), (0, 0.10 if name == "CrouchWalk" else 0, drop - 0.014 * bob * (1.8 if name == "Run" else 1)))
            R.key("spine", f, (lean, 0, -6 * sw if not side else 8))
            if name == "Run":     # rifle carried low across the body
                R.upper(f, 0, (0.055 + 0.010 * sw, 0.055, -0.115 + 0.012 * bob), (26, 0, 34 + 4 * sw), lean=lean, twist=5 * sw + 16)
            else:
                R.upper(f, 0, (0.004 * sw, 0, 0.005 * bob), lean=lean)
        R.bake(name, N)

    # ---- crouched: right knee low, left foot forward
    R.clear()
    for f in (0, 30, 60):
        b = 1.0 if f == 30 else 0.0
        R.key("pelvis", f, (0, 0, -14), (0, 0.09, -0.400 - 0.004 * b))
        R.key("spine", f, (12, 0, 14))
        R.upper(f, b, lean=12)
        R.foot(0, f, (0.12, -0.24, 0.09)); R.foot(1, f, (-0.13, 0.26, 0.12), 32)
    R.bake("Crouch", 60)

    # ---- in the air
    R.clear()
    for f in (0, 8, 16):
        b = 1.0 if f == 8 else 0.0
        R.key("pelvis", f, (0, 0, -6), (0, 0, 0.02))
        R.key("spine", f, (8, 0, 6))
        R.upper(f, b, (0, 0.01, -0.02), lean=8)
        R.foot(0, f, (0.10, -0.16, 0.30 + 0.01 * b), 10); R.foot(1, f, (-0.10, 0.17, 0.24 - 0.01 * b), 40)
    R.bake("Jump", 16)

    # ---- reloads: the support hand leaves the weapon, goes to the chest rig, and comes back with a magazine
    for kind, name in (("rifle", "Reload"), ("pistol", "PistolReload")):
        R.clear(); R.hold(kind)
        L = R.hands[kind][1]
        home = L.location.copy()
        inv = (L.parent.matrix_world @ L.parent.pose.bones["gun"].matrix @ Matrix.Translation((0, R.pb["gun"].length, 0)) @ L.matrix_parent_inverse).inverted()
        at = lambda v: inv @ (GUN + Vector(v))
        mag = (0.045, -0.050, -0.105) if kind == "rifle" else (0.045, 0.060, -0.110)
        rig_ = (0.17, 0.115, -0.13) if kind == "rifle" else (0.10, 0.30, -0.22)
        for f, v in ((0, None), (8, mag), (13, mag), (22, rig_), (28, rig_), (38, mag), (42, mag), (50, None), (60, None)):
            L.location = home if v is None else at(v)
            L.keyframe_insert("location", frame=f)
        for f, k in ((0, 0), (8, 1), (42, 1), (45, 1.2), (52, 0), (60, 0)):
            R.key("pelvis", f, (0, 0, -12 if kind == "rifle" else 0), (0, 0, -0.03))
            R.key("spine", f, (4, 0, 12 if kind == "rifle" else 0))
            R.upper(f, 0, (0, 0.03 * k, -0.03 * k), (-16 * k, -22 * k, 0), lean=4 - 12 * k)
            R.foot(0, f, (0.115, -0.13, 0.09)); R.foot(1, f, (-0.125, 0.12, 0.09))
        R.bake(name, 60)
        L.location = home

    # ---- two-handed pistol stance (upper body)
    R.clear(); R.hold("pistol")
    for f in (0, 30, 60):
        b = 1.0 if f == 30 else 0.0
        R.key("pelvis", f, (0, 0, 0), (0, 0, -0.03))
        R.key("spine", f, (4, 0, 0))
        R.upper(f, b, (0, 0, 0.003 * b), lean=4)
        R.foot(0, f, (0.125, -0.06, 0.09)); R.foot(1, f, (-0.125, 0.08, 0.09))
    R.bake("Pistol", 60)

    # ---- hit: the knees give way and the student goes down on their back
    R.clear(); R.hold("rifle")
    for f, pitch, z, y, arm in ((0, 0, -0.03, 0, 0), (5, -12, -0.05, 0.03, 0.2), (14, -26, -0.40, 0.18, 0.6), (24, -74, -0.79, 0.34, 1), (28, -86, -0.80, 0.36, 1), (40, -86, -0.80, 0.36, 1)):
        R.key("pelvis", f, (pitch, 0, 0), (0, y, z))
        R.key("spine", f, (-3 * arm, 0, 0))
        R.upper(f, 0, (0.03 * arm, 0.13 * arm, -0.06 * arm), (66 * arm, 0, 28 * arm), lean=16 * arm)
        R.foot(0, f, (0.13, -0.13 - 0.36 * arm, 0.09), 10 * arm); R.foot(1, f, (-0.14, 0.10 - 0.42 * arm, 0.09), 10 * arm)
    R.bake("Death", 40)


# ------------------------------------------------------------------------------------------------ export
def fbx(path, objects, anim):
    bpy.ops.object.select_all(action="DESELECT")
    for o in objects:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.export_scene.fbx(
        filepath=path, use_selection=True, object_types={"ARMATURE", "MESH"}, apply_scale_options="FBX_SCALE_ALL",
        axis_forward="-Y", axis_up="Z", add_leaf_bones=False, use_armature_deform_only=False, mesh_smooth_type="FACE",
        bake_anim=anim, bake_anim_use_all_actions=True, bake_anim_use_nla_strips=False,
        bake_anim_force_startend_keying=True, bake_anim_simplify_factor=0.0)
    print("exported", path)


def load_gun(name, length):
    """The game's weapon model placed on the gun bone (previews only)."""
    vs, fs = [], []
    for line in open(os.path.join(GUNS, name + "_obj.txt")):
        q = line.split()
        if q and q[0] == "v":
            vs.append([float(a) for a in q[1:4]])
        elif q and q[0] == "f":
            fs.append([int(a.split("/")[0]) - 1 for a in q[1:]])
    k = length / (max(v[0] for v in vs) - min(v[0] for v in vs)) / 100
    me = bpy.data.meshes.new(name)
    me.from_pydata([(-v[2] * k, -v[0] * k, v[1] * k) for v in vs], [], fs)
    me.materials.append(material("Gun", (0.03, 0.03, 0.035), 0.4))
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def stage(scene, res=(420, 560)):
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", "SUN"))
    sun.data.energy, sun.rotation_euler = 3.5, (rad(48), rad(8), rad(-32))
    scene.collection.objects.link(sun)
    wd = bpy.data.worlds.new("W")
    wd.use_nodes = True
    wd.node_tree.nodes["Background"].inputs[0].default_value = (0.62, 0.70, 0.80, 1)
    scene.world = wd
    scene.render.engine, scene.cycles.samples, scene.cycles.device = "CYCLES", 12, "CPU"
    scene.view_settings.view_transform = "Standard"
    scene.render.resolution_x, scene.render.resolution_y = res
    return cam


def shot(scene, cam, name, eye, look, lens=50):
    cam.location = eye
    cam.rotation_euler = (Vector(look) - Vector(eye)).to_track_quat("-Z", "Y").to_euler()
    cam.data.lens = lens
    scene.render.filepath = os.path.join(PREV, name + ".png")
    bpy.ops.render.render(write_still=True)


def make_student(n):
    scene = reset()
    p = STUDENTS[n - 1]
    body = build_body(p).to_object("LegonStudent%d" % n, materials_for(p, n))
    weights = CURRENT["w"]
    assert len(weights) == len(body.data.vertices)
    R = Rig(scene)
    for b in ORDER:
        body.vertex_groups.new(name=b)
    for i, w in enumerate(weights):
        for b, x in w.items():
            body.vertex_groups[b].add([i], x, "REPLACE")
    body.parent = R.ob
    body.modifiers.new("Armature", "ARMATURE").object = R.ob
    make_clips(R)
    for b in R.pb:
        for c in list(b.constraints):
            b.constraints.remove(c)
    for o in list(scene.objects):
        if o.type == "EMPTY":
            bpy.data.objects.remove(o, do_unlink=True)
    keep = {a.name for a in R.actions}
    for a in list(bpy.data.actions):
        if a.name not in keep:
            bpy.data.actions.remove(a)
    R.ob.animation_data_create()
    R.ob.animation_data.action = None
    scene.frame_start, scene.frame_end = 0, 60
    fbx(os.path.join(OUT, "LegonStudent%d.fbx" % n), [R.ob, body], True)
    print("student", n, "triangles", sum(len(f.vertices) - 2 for f in body.data.polygons))
    if PREV:
        cam = stage(scene)
        guns = {"r": load_gun("AssaultRifle2_1", 78), "p": load_gun("Pistol_1", 20)}
        clips = os.environ.get("LEGON_CLIPS", "Idle:0").split(",")
        for c in clips:
            a, f = c.split(":")
            R.ob.animation_data.action = bpy.data.actions[a]
            scene.frame_set(int(f))
            bpy.context.view_layer.update()
            for k, g in guns.items():
                g.hide_render = (k == "p") != a.startswith("Pistol")
                g.matrix_world = R.pb["gun"].matrix @ R.ob.data.bones["gun"].matrix_local.inverted() @ Matrix.Translation(GUN)
            shot(scene, cam, "s%d_%s_%s" % (n, a, f), (-1.9, -3.4, 1.55), (0, -0.1, 0.92), 58)
            if os.environ.get("LEGON_HANDS"):
                shot(scene, cam, "s%d_%s_%s_hl" % (n, a, f), (1.25, -0.9, 1.45), (-0.02, -0.38, 1.30), 62)
                shot(scene, cam, "s%d_%s_%s_hr" % (n, a, f), (-1.25, -0.9, 1.45), (-0.05, -0.36, 1.30), 62)
            if os.environ.get("LEGON_CLOSE"):
                shot(scene, cam, "s%d_%s_%s_face" % (n, a, f), (0.45, -1.5, 1.60), (0, -0.1, 1.50), 62)
                shot(scene, cam, "s%d_%s_%s_back" % (n, a, f), (1.6, 3.2, 1.8), (0, 0, 0.98), 58)


# ------------------------------------------------------------------------------------------------ first-person arms
def hand_fp(M, wrist, fwd, palm, s, curl):
    """A gloved hand: wrist position, direction to the knuckles, palm normal, side; fingers wrap towards the palm."""
    W, F, P = Vector(wrist), Vector(fwd).normalized(), Vector(palm).normalized()
    P = (P - F * P.dot(F)).normalized()
    S = F.cross(P) * s                      # towards the thumb
    w = {"root": 1}
    at = lambda f, t, p: W + F * f + S * t + P * p
    M.loft([(at(-0.030, 0, 0), 0.031, 0.027, w, S, P), (at(0.000, 0, 0), 0.034, 0.023, w, S, P), (at(0.040, 0, 0), 0.043, 0.019, w, S, P),
            (at(0.078, 0, 0.001), 0.044, 0.016, w, S, P), (at(0.090, 0, 0.002), 0.038, 0.012, w, S, P)], "glove", 16, 0.8)
    for i, t in enumerate((0.032, 0.011, -0.011, -0.031)):
        L = (0.96, 1.05, 1.0, 0.82)[i]
        a, ang, r = at(0.084, t, 0.004), rad(12), 0.0112
        pts, rr = [a], [r]
        for seg, c in ((0.036, curl), (0.028, curl * 1.15), (0.020, curl * 0.8)):
            ang += rad(c)
            a = a + (F * math.cos(ang) + P * math.sin(ang)) * seg * L
            pts.append(a); r *= 0.93; rr.append(r)
        M.tube(pts[:2], [rr[0] + 0.0012, rr[1] + 0.0010], w, "glove", 10)
        M.tube(pts[1:], rr[1:], w, "skin", 10)
    M.tube([at(0.018, 0.034, 0.004), at(0.045, 0.052, 0.020), at(0.068, 0.052, 0.040), at(0.084, 0.044, 0.050)], [0.0155, 0.0140, 0.0118, 0.0098], w, "skin", 10)


def make_arms(kind):
    """Weapon space: forward -Y, up +Z, the player's right is -X; the origin is the weapon's grip."""
    scene = reset()
    M = Mesh()
    w = {"root": 1}
    g = lambda fwd, right, up: Vector((-right, -fwd, up)) / 100      # cm along the weapon
    if kind == "Rifle":
        rw, rf, rp, lw, lf, lp = g(-8.5, 3.2, 1.5), g(1, -0.10, 0.12) , g(0, -1, 0), g(20, -6.5, 1.5), g(0.75, 0.55, 0.42), g(0.1, 0.45, 1)
        re, le = g(-33, 15, -14), g(-2, -20, -15)
    elif kind == "Shotgun":
        rw, rf, rp, lw, lf, lp = g(-9.0, 3.2, 0.5), g(1, -0.10, -0.12), g(0, -1, 0), g(28, -6.5, -6.5), g(0.75, 0.55, 0.42), g(0.1, 0.45, 1)
        re, le = g(-33, 15, -15), g(5, -21, -22)
    else:
        rw, rf, rp, lw, lf, lp = g(-8.0, 2.6, -0.5), g(1, -0.08, 0.10), g(0, -1, 0), g(-6.5, -5.8, -3.5), g(0.92, 0.36, 0.16), g(-0.2, 1, 0.1)
        re, le = g(-31, 12, -13), g(-28, -17, -15)
    hand_fp(M, rw, rf, rp, 1, 58 if kind != "Shotgun" else 52)
    hand_fp(M, lw, lf, lp, -1, 44 if kind != "Pistol" else 50)
    for wr, el, d in ((rw, re, rf), (lw, le, lf)):
        a = wr - Vector(d).normalized() * 0.020
        ax = (el - a).normalized()
        u = ax.cross(Vector((0, 0, 1))).normalized()
        v = ax.cross(u).normalized()
        ln = (el - a).length
        at = lambda t, r: (a + ax * ln * t, r, r * 1.06, w, u, v)
        M.loft([at(0.0, 0.0265), at(0.12, 0.0285), at(0.28, 0.0335)], "skin", 18)
        M.loft([at(0.17, 0.0385), at(0.20, 0.0400), at(0.50, 0.0450), at(0.80, 0.0490), at(1.05, 0.0510)], "sleeve", 18)
    mats = {"glove": material("Glove", (0.035, 0.035, 0.038)), "skin": material("Skin", STUDENTS[0]["skin"], 0.55), "sleeve": material("Sleeve", STUDENTS[1]["top"], 0.9)}
    ob = M.to_object("LegonArms_" + kind, mats)
    fbx(os.path.join(OUT, "LegonArms_%s.fbx" % kind), [ob], False)
    if PREV:
        cam = stage(scene, (640, 400))
        name, ln = {"Rifle": ("AssaultRifle2_1", 78), "Shotgun": ("Shotgun_1", 82), "Pistol": ("Pistol_1", 20)}[kind]
        load_gun(name, ln)
        eye = g(-46, -20, 22) if kind != "Pistol" else g(-42, -16, 18)
        cam.data.clip_start = 0.01
        shot(scene, cam, "arms_%s_eye" % kind, eye, eye + g(100, 0, 0), 16.5)
        shot(scene, cam, "arms_%s_left" % kind, g(10, -75, 22), g(8, 0, 0), 40)
        shot(scene, cam, "arms_%s_right" % kind, g(0, 75, 22), g(5, 0, 0), 40)


# the mesh object loses the weight list, so remember it per build
CURRENT = {}
_to_object = Mesh.to_object


def _keep(self, name, mats):
    CURRENT["w"] = self.w
    return _to_object(self, name, mats)


Mesh.to_object = _keep

if __name__ == "__main__":
    what = ONLY.split(",") if ONLY else ["1", "2", "3", "4", "Rifle", "Shotgun", "Pistol"]
    for x in what:
        make_student(int(x)) if x.isdigit() else make_arms(x)
