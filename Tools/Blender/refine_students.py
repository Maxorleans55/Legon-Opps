"""
Legon Ops - the refined students: MakeHuman bodies (MPFB2, CC0), skins, eyes, hair and clothes, fitted to the game's
own skeleton and clips from make_student.py, so nothing in the game code changes.

    python3 refine_students.py -- <guns_folder> <output_folder>      (needs bpy, numpy, pillow)
MPFB_DATA = mpfb2/src/mpfb/data, HF_DATA = humanforge/assets/human (the ready-converted MakeHuman system assets, CC0)
"""
import math, os, sys
import numpy as np
import bpy, bmesh
from mathutils import Matrix, Quaternion, Vector
from mathutils.bvhtree import BVHTree
import make_student as ms
import mh, texs

NAVY, GOLD, WHITE, STONE = ms.NAVY, ms.GOLD, ms.WHITE, ms.STONE
OUT, PREV = ms.OUT, ms.PREV
TEX = os.path.join(OUT, "Textures")
LOOK = {
    1: dict(sex="male", suit="male_casualsuit04", logo=(.557, .167, .066, 0, -1), top=NAVY, trim=GOLD, legs=STONE, shoes="shoes06", skin="young_african_male", skin_gain=1.0, brow="eyebrow001", hair=None,
            face=[("nose/nose-scale-horiz-incr", .35), ("chin/chin-width-incr", .3), ("mouth/mouth-scale-horiz-incr", .2)]),
    2: dict(sex="female", suit="male_casualsuit02", logo=(.557, .167, .066, 0, -1), top=GOLD, trim=NAVY, legs=(.012, .022, .060), shoes="shoes06", skin="young_african_female", skin_gain=1.05, brow="eyebrow006", hair="braids",
            face=[("mouth/mouth-lowerlip-volume-incr", .4), ("eyes/l-eye-scale-incr", .3), ("eyes/r-eye-scale-incr", .3)]),
    3: dict(sex="male", suit="male_casualsuit01", logo=None, top=WHITE, trim=NAVY, legs=(.012, .022, .060), shoes="shoes01", shoe_col=(.055, .022, .010), skin="middleage_african_male", skin_gain=.80, brow="eyebrow003", hair="afro01",
            face=[("chin/chin-height-incr", .3), ("cheek/l-cheek-bones-incr", .4), ("cheek/r-cheek-bones-incr", .4)], glasses=True, tie=True),
    4: dict(sex="female", suit="female_casualsuit01", logo=(.795, .232, .082, 1, 1), top=NAVY, trim=WHITE, legs=(.030, .032, .040), shoes="shoes06", skin="young_african_female", skin_gain=.82, brow="eyebrow008", hair="puff",
            face=[("cheek/l-cheek-volume-incr", .4), ("cheek/r-cheek-volume-incr", .4), ("mouth/mouth-upperlip-volume-incr", .3)]),
    5: dict(sex="male", suit="male_casualsuit02", logo=(.557, .167, .066, 0, -1), top=(.105, .110, .058), trim=(.075, .080, .042), legs=(.070, .075, .042), shoes="shoes01", shoe_col=(.022, .018, .014), skin="young_african_male", skin_gain=.95,
            brow="eyebrow001", hair=None, face=[("chin/chin-width-incr", .5)], gloves=True, soldier=True, muscle=.6),
}
BONE = {"Hips": {"pelvis": 1}, "Spine": {"spine": .8, "pelvis": .2}, "Spine1": {"spine": .5, "chest": .5}, "Spine2": {"chest": 1}, "Neck": {"neck": 1}, "Head": {"head": 1}}
for S, s in (("Left", "l"), ("Right", "r")):
    BONE.update({S + "Shoulder": {"clavicle_" + s: 1}, S + "Arm": {"upperarm_" + s: 1}, S + "ForeArm": {"lowerarm_" + s: 1}, S + "Hand": {"hand_" + s: 1},
                 S + "UpLeg": {"thigh_" + s: 1}, S + "Leg": {"calf_" + s: 1}, S + "Foot": {"foot_" + s: 1}, S + "ToeBase": {"foot_" + s: 1}})
NAMES = [b["name"].replace("mixamorig:", "") for b in mh.MAN["bones"]]
def merged(i):
    n = NAMES[i]
    return BONE.get(n) or {"hand_" + ("l" if n.startswith("Left") else "r"): 1}


def rot_between(a, b):
    return np.array(Vector(a).rotation_difference(Vector(b)).to_matrix())
def about(axis, deg):
    return np.array(Matrix.Rotation(math.radians(deg), 3, Vector(axis)))


class Body:
    def __init__(self, p):
        self.p = p
        f = p["sex"] == "female"
        v = mh.base_obj()
        m = "macrodetails/"
        t = lambda n, w=1.0: mh.target(v, n, w)
        t(m + "african-%s-young" % p["sex"])
        mus = p.get("muscle", .35 if not f else .1)
        t(m + "universal-%s-young-averagemuscle-averageweight" % p["sex"], 1 - mus)
        t(m + "universal-%s-young-maxmuscle-averageweight" % p["sex"], mus)
        t(m + "proportions/%s-young-averagemuscle-averageweight-idealproportions" % p["sex"], .6)
        for n, w in p["face"]:
            t(n, w)
        self.v = v
        self.f = f
        # to metres, in the game's space: feet on the floor, shoulders at the skeleton's height
        b = mh.to_blender(v)
        J = {n: b[q["head"]].mean(0) for n, q in zip(NAMES, mh.MAN["bones"])}
        z0 = b[mh.MAN["groundVerts"]].mean(0)[2]
        z0 = b[:13380, 2].min()
        self.k = 1.40 / (J["LeftArm"][2] - z0)
        self.o = np.array([0, J["LeftArm"][1], z0])
        self.J = {n: (q - self.o) * self.k for n, q in J.items()}
        self.solve()

    def solve(self):
        J, T = self.J, {}
        rest = {n: (np.array(h, float), np.array(e, float)) for n, _, h, e in ms.BONES}
        I = np.eye(3)
        for n in NAMES:
            T[n] = (I, J[n], J[n])                        # rotation, from, to
        self.twist = {}
        for S, s in (("Left", "l"), ("Right", "r")):
            sg = 1 if S == "Left" else -1
            def limb(n, nxt, bone, base=I):
                a, b = J[n], J[nxt]
                h, e = rest[bone]
                d = base @ (b - a)
                R = rot_between(d / np.linalg.norm(d), (e - h) / np.linalg.norm(e - h)) @ base
                u = (b - a) / np.linalg.norm(b - a)
                st = np.linalg.norm(e - h) / np.linalg.norm(b - a)
                T[n] = (R @ (I + (st - 1) * np.outer(u, u)), a, h)
                return R
            R = limb(S + "Arm", S + "ForeArm", "upperarm_" + s)
            R = limb(S + "ForeArm", S + "Hand", "lowerarm_" + s, R)
            w = J[S + "Hand"]
            d = R @ (J[S + "HandMiddle1"] - w)
            H = rot_between(d / np.linalg.norm(d), (0, 0, -1)) @ R
            side = H @ (J[S + "HandIndex1"] - J[S + "HandPinky1"]); side[2] = 0     # should point forwards (-Y)
            ang = math.degrees(math.atan2(side[0], -side[1]))
            H = about((0, 0, 1), -ang) @ H
            self.twist[S] = (-ang, rest["lowerarm_" + s])
            wr = rest["lowerarm_" + s][1]
            T[S + "Hand"] = (H, w, wr)
            # fingers curled round a grip; the right forefinger lies along the trigger
            ax = H @ (J[S + "HandIndex1"] - J[S + "HandPinky1"]); ax /= np.linalg.norm(ax)
            for fg, cur in (("Index", (22, 42, 26) if S == "Right" else (46, 58, 34)), ("Middle", (52, 64, 36)), ("Ring", (56, 66, 38)), ("Pinky", (58, 66, 38)), ("Thumb", (10, 22, 28))):
                Rf, to, prev = H, None, None
                for i in (1, 2, 3):
                    n = "%sHand%s%d" % (S, fg, i)
                    to = wr + H @ (J[n] - w) if i == 1 else to + Rf @ (J[n] - J[prev])
                    axis = ax if fg != "Thumb" else np.array([0, -.35, -1.0]) / 1.06 * 1.0
                    c = cur[i - 1] * (1 if fg != "Thumb" else 1)
                    Rf = about(axis, (c if S == "Right" else -c) * (1 if fg != "Thumb" else -1)) @ Rf
                    T[n] = (Rf, J[n], to); prev = n
            R = limb(S + "UpLeg", S + "Leg", "thigh_" + s)
            R = limb(S + "Leg", S + "Foot", "calf_" + s, R)
            # the foot turned straight, sole flat on the ground
            d = J[S + "ToeBase"] - J[S + "Foot"]; a = math.degrees(math.atan2(d[0], -d[1]))
            to = rest["calf_" + s][1].copy(); to[2] = J[S + "Foot"][2]
            T[S + "Foot"] = (about((0, 0, 1), -a * .75), J[S + "Foot"], to)
            Rt = T[S + "Foot"][0]
            T[S + "ToeBase"] = (Rt, J[S + "ToeBase"], to + Rt @ d)
            # the calf ends where the foot really is
            h, _ = rest["calf_" + s]
            aa, bb = J[S + "Leg"], J[S + "Foot"]
            u = (bb - aa) / np.linalg.norm(bb - aa)
            st = np.linalg.norm(to - h) / np.linalg.norm(bb - aa)
            T[S + "Leg"] = (rot_between(u, (to - h) / np.linalg.norm(to - h)) @ (I + (st - 1) * np.outer(u, u)), aa, h)
        self.T = T

    def pose(self, raw, jo, we):
        """raw: MakeHuman space positions. Returns game-space rest positions and merged weights."""
        p = (mh.to_blender(raw) - self.o) * self.k
        out = np.zeros_like(p)
        we = we / we.sum(1, keepdims=True)
        for c in range(4):
            for j in np.unique(jo[:, c]):
                m = (jo[:, c] == j) & (we[:, c] > 0)
                if not m.any(): continue
                R, a, b = self.T[NAMES[j]]
                q = (p[m] - a) @ R.T + b
                n = NAMES[j]
                if n.endswith("ForeArm"):                 # the forearm twists gradually towards the wrist
                    ang, (h, e) = self.twist["Left" if n.startswith("Left") else "Right"]
                    u = (e - h) / np.linalg.norm(e - h)
                    t = np.clip((q - h) @ u / np.linalg.norm(e - h), 0, 1)
                    th = np.radians(ang) * t
                    r = q - h
                    q = h + r * np.cos(th)[:, None] + np.cross(np.array([0, 0, 1.0]), r) * np.sin(th)[:, None] + np.outer(r[:, 2] * (1 - np.cos(th)), [0, 0, 1.0])
                out[m] += we[m, c:c + 1] * q
        ws = []
        for i in range(len(p)):
            d = {}
            for c in range(4):
                if we[i, c] > .004:
                    for b, x in merged(jo[i, c]).items(): d[b] = d.get(b, 0) + x * we[i, c]
            ws.append(d)
        return out, ws


class Part:
    """vertices, weights, triangles and per-corner uv, with one material name"""
    def __init__(self, P, W, T, UV, mat): self.P, self.W, self.T, self.UV, self.mat = P, W, T, UV, mat

def weld(P, W, T, UV):
    key = {}; idx = np.zeros(len(P), int); keep = []
    for i, q in enumerate(np.round(P, 5)):
        k = tuple(q)
        if k not in key: key[k] = len(keep); keep.append(i)
        idx[i] = key[k]
    return P[keep], [W[i] for i in keep], idx[T], UV[T]

def body_part(B):
    g = mh.glb("body.glb.gz")
    mi = g["_MH"][:, 0].astype(int)
    P, W = B.pose(B.v[mi], g["JOINTS_0"].astype(int), g["WEIGHTS_0"])
    T = g["INDEX"].astype(int).reshape(-1, 3)
    return P, W, T, g["TEXCOORD_0"], mi

def piece(B, kind, pid):
    q = mh.proxy(B.v, kind, pid)
    P, W = B.pose(q["P"], q["J"], q["W"])
    return P, W, q["T"], q["UV"], q["man"]


def mat_tex(name, path, rough, alpha=False, normal=None):
    m = bpy.data.materials.new(name); m.use_nodes = True
    nt = m.node_tree; n = nt.nodes["Principled BSDF"]; n.inputs["Roughness"].default_value = rough
    t = nt.nodes.new("ShaderNodeTexImage"); t.image = bpy.data.images.load(path)
    nt.links.new(t.outputs["Color"], n.inputs["Base Color"])
    if alpha: nt.links.new(t.outputs["Alpha"], n.inputs["Alpha"])
    if normal:
        i = nt.nodes.new("ShaderNodeTexImage"); i.image = bpy.data.images.load(normal); i.image.colorspace_settings.name = "Non-Color"
        q = nt.nodes.new("ShaderNodeNormalMap"); nt.links.new(i.outputs["Color"], q.inputs["Color"]); nt.links.new(q.outputs["Normal"], n.inputs["Normal"])
    return m


def islands(q):
    """which triangles of the outfit are shirt, trousers and (if it has them) shoes"""
    par = list(range(len(q.P)))
    def f(i):
        while par[i] != i: par[i] = par[par[i]]; i = par[i]
        return i
    for a, b, c in q.T: par[f(a)] = f(b); par[f(b)] = f(c)
    grp = {}
    for i in range(len(q.P)): grp.setdefault(f(i), []).append(i)
    kind = {}
    for r, v in grp.items():
        z = q.P[v][:, 2]
        kind[r] = "shoes" if z.max() < .3 else "legs" if z.min() < .5 else "shirt"
    out = {"shirt": [], "legs": [], "shoes": []}
    for t, u in zip(q.T, q.UV): out[kind[f(t[0])]].append(u)
    print("  islands", {k: len(v) for k, v in out.items()})
    return out

def tuck(q):
    """the waist of the trousers goes a little further in, so pockets do not poke through the shirt"""
    par = list(range(len(q.P)))
    def f(i):
        while par[i] != i: par[i] = par[par[i]]; i = par[i]
        return i
    for a, b, c in q.T: par[f(a)] = f(b); par[f(b)] = f(c)
    root = np.array([f(i) for i in range(len(q.P))])
    for r in set(root):
        m = root == r
        if q.P[m][:, 2].min() < .5:
            t = np.clip((q.P[:, 2] - .88) / .06, 0, 1) * m * .010
            d = q.P[:, :2] - np.array([0, .01]); d /= np.maximum(np.linalg.norm(d, axis=1), .01)[:, None]
            q.P[:, :2] -= d * t[:, None]

def build(n):
    p = LOOK[n]; old = ms.STUDENTS[min(n, 4) - 1]
    B = Body(p)
    os.makedirs(TEX, exist_ok=True)
    tx = lambda k: os.path.join(TEX, "T_LOS%d_%s.png" % (n, k) if n < 5 else "T_LOE_%s.png" % k)
    parts = []
    hide = set()
    P, W, T, UV, man = piece(B, "clothes", p["suit"]); cloth_nrm = man.get("normalTexture")
    for a, b in man["deleteVerts"]: hide.update(range(a, b + 1))
    charts = Part(P, W, T, UV[T], "")
    cl = Part(*weld(P, W, T, UV), "Cloth"); parts.append(cl)
    if p["suit"] != "male_casualsuit01": tuck(cl)
    P, W, T, UV, man = piece(B, "clothes", p["shoes"])
    T = T[P[T][:, :, 2].min(1) < .105]                 # no socks poking out of the trousers
    for a, b in man["deleteVerts"]: hide.update(range(a, b + 1))
    parts.append(Part(*weld(P, W, T, UV), "Shoes"))
    P, W, T, UV, mi = body_part(B)
    keep = [t for t in T if not all(mi[i] in hide for i in t)]
    q = weld(P, W, np.array(keep), UV)
    skin = Part(*q, "Skin")
    parts.append(skin)
    P, W, T, UV, man = piece(B, "eyes", "high-poly")
    cu = UV[T].mean(1)
    T = T[~((cu[:, 0] > .84) & (cu[:, 1] > .84))]        # the clear outer shell
    parts.append(Part(*weld(P, W, T, UV), "Eye"))
    P, W, T, UV, man = piece(B, "eyebrows", p["brow"]); parts.append(Part(P, W, T, UV[T], "Brow"))
    P, W, T, UV, man = piece(B, "eyelashes", "eyelashes02" if B.f else "eyelashes01"); parts.append(Part(P, W, T, UV[T], "Lash"))
    if p["hair"] == "afro01":
        P, W, T, UV, man = piece(B, "hair", "afro01"); parts.append(Part(P, W, T, UV[T], "Hair"))
    if p.get("gloves"):                                   # the hands in their own material
        hand = np.array([sum(x for b, x in w.items() if b.startswith("hand_")) > .5 for w in skin.W])
        m = hand[skin.T].all(1)
        parts.append(Part(skin.P, skin.W, skin.T[m], skin.UV[m], "glove"))
        skin.T, skin.UV = skin.T[~m], skin.UV[~m]
    # textures
    texs.cloth(p["suit"], p["top"], p["trim"], p["legs"], islands(charts), p["logo"], out=tx("Cloth"))
    texs.plain("skins/" + p["skin"] + "_2k", tx("Skin"), gain=p["skin_gain"] * 1.12)
    texs.plain("eyes/brown", tx("Eye"))
    texs.plain("textures/eyebrows-" + p["brow"], tx("Brow"), col=(.008, .006, .005), alpha=True, strength=.4)
    texs.plain("textures/eyelashes-" + ("eyelashes02" if B.f else "eyelashes01"), tx("Lash"), col=(.004, .003, .003), alpha=True, strength=.2)
    texs.plain("textures/clothes-" + p["shoes"], tx("Shoes"), gain=p.get("shoe_gain", 1), col=p.get("shoe_col"), strength=.6)
    if p["hair"] == "afro01": texs.plain("textures/hair-afro01", tx("Hair"), col=(.012, .010, .009), alpha=True, strength=.8)
    if cloth_nrm: texs.plain(cloth_nrm.replace(".webp", ""), tx("ClothN"))
    mats = {"Cloth": (tx("Cloth"), .9, False, tx("ClothN") if cloth_nrm else None), "Skin": (tx("Skin"), .52, False, None), "Shoes": (tx("Shoes"), .7, False, None), "Eye": (tx("Eye"), .15, False, None),
            "Brow": (tx("Brow"), .8, True, None), "Lash": (tx("Lash"), .8, True, None), "Hair": (tx("Hair"), .85, True, None)}
    # everything so far, for the gear to sit on
    V, F = [], []
    for q in parts[:3]:
        F += [[int(i) + len(V) for i in t] for t in q.T]; V += [Vector(x) for x in q.P]
    tree = BVHTree.FromPolygons(V, F)
    # the same without the arms, for things strapped round the trunk
    arm = [sum(x for b, x in w.items() if b[:5] in ("upper", "lower", "hand_")) > .45 for q in parts[:3] for w in q.W]
    trunk = BVHTree.FromPolygons(V, [f for f in F if not any(arm[i] for i in f)])
    B.SP, B.SW = cl.P, cl.W
    M = gear(B, p, old, tree, trunk)
    return p, old, parts, mats, M


def gear(B, p, old, full, tree):
    trunk = tree
    """Chest rig, belt, holster, knee pads, backpack, hair pieces and glasses, sitting on the clothed body."""
    M = ms.Mesh()
    def surf(ang, z, c=(0, 0)):
        d = Vector((math.cos(ang), math.sin(ang), 0))
        o = Vector((c[0], c[1], z)) + d * .6
        h = tree.ray_cast(o, -d, .6)
        return (h[0] - Vector((c[0], c[1], z))).to_2d().length if h[0] else .1
    def band(rows, mat, thick, w, sides=40, keep=None, c=(0, .01)):
        """rows: heights; a shell that follows the body at each height, arms ignored"""
        rad = []
        for z in rows:
            r = []
            for i in range(sides):
                a = 2 * math.pi * i / sides
                r.append(min(surf(a, z, c), .215))
            r = [max(r[i], .5 * (r[i - 1] + r[(i + 1) % sides])) for i in range(sides)]
            rad.append([(r[i - 1] + r[i] * 2 + r[(i + 1) % sides]) / 4 for i in range(sides)])
        vs, ws = [], []
        for lay in (0, 1):
            for z, r, wt in zip(rows, rad, w):
                for i in range(sides):
                    a = 2 * math.pi * i / sides; q = r[i] + (thick if lay else -.004)
                    vs.append((c[0] + math.cos(a) * q, c[1] + math.sin(a) * q, z)); ws.append(wt)
        n = len(rows); f = []
        for j in range(n - 1):
            for i in range(sides):
                k = (i + 1) % sides; b = n * sides
                f.append([b + j * sides + i, b + j * sides + k, b + (j + 1) * sides + k, b + (j + 1) * sides + i])
        for i in range(sides):
            k = (i + 1) % sides; b = n * sides; t = (n - 1) * sides
            f += [[i, k, b + k, b + i], [b + t + i, b + t + k, t + k, t + i]]
        M.add(vs, ws, f, mat, True)
        return rad
    front = lambda z, x: -(tree.ray_cast(Vector((x, -.6, z)), Vector((0, 1, 0)), .8)[0] or Vector((0, -.12, 0))).y
    back = lambda z, x: (tree.ray_cast(Vector((x, .6, z)), Vector((0, -1, 0)), .8)[0] or Vector((0, .12, 0))).y
    band([1.185, 1.215, 1.245, 1.275], "rig", .010, [{"chest": .5, "spine": .5}, {"chest": .7, "spine": .3}, {"chest": .85, "spine": .15}, {"chest": 1}])
    for x in (-.105, -.035, .035, .105):
        y = -front(1.225, x) - .024
        r = -math.degrees(math.atan2(front(1.225, x + .03) - front(1.225, x - .03), .06))
        M.box((x, y, 1.218), (.060, .036, .118), {"chest": .7, "spine": .3}, "rig", .35, (0, 0, -r))
        M.box((x, y - .006, 1.262), (.057, .034, .038), {"chest": .85, "spine": .15}, "rig2", .35, (0, 0, -r))
    band([.985, 1.000, 1.022], "gear", .007, [{"pelvis": 1}, {"pelvis": .9, "spine": .1}, {"pelvis": .8, "spine": .2}])
    sx = surf(math.pi, .92, (0, .01))
    M.box((-sx - .018, 0, .905), (.040, .075, .150), {"pelvis": .4, "thigh_r": .6}, "gear", .4)
    # knee pads
    for s, n in ((1, "l"), (-1, "r")):
        x = .095 * s
        yk = front(.515, x)
        wt = {"thigh_" + n: .5, "calf_" + n: .5}
        M.loft([((x, -yk - .004, z), w_, .020, wt, (1, 0, 0), (0, 1, 0)) for z, w_ in ((.452, .026), (.470, .038), (.510, .044), (.550, .040), (.572, .028))], "gear", 14, .7)
        for z in (.480, .545):
            cy = (back(z, x) - front(z, x)) / 2; ry = (back(z, x) + front(z, x)) / 2
            hx = abs((tree.ray_cast(Vector((x + .3 * s, cy, z)), Vector((-s, 0, 0)), .4)[0] or Vector((x + .06 * s, 0, 0))).x - x)
            M.loft([((x, cy, z - .010), hx + .003, ry + .003, wt), ((x, cy, z + .010), hx + .003, ry + .003, wt)], "gear", 18, .95, caps=False)
    tree = full
    # backpack, resting on the back
    by = back(1.30, .05)
    M.box((0, by + .062, 1.245), (.285, .130, .380), {"chest": 1}, "bag", .55)
    M.box((0, by + .139, 1.165), (.225, .045, .180), {"chest": 1}, "bag2", .55)
    M.box((0, by + .135, 1.345), (.180, .030, .090), {"chest": 1}, "bag2", .55)
    M.tube([(-.05, by + .067, 1.435), (-.03, by + .067, 1.465), (.03, by + .067, 1.465), (.05, by + .067, 1.435)], [.008] * 4, {"chest": 1}, "bag2", 6)
    for s in (1, -1):
        x = .088 * s; path = []
        top = tree.ray_cast(Vector((x, 0, 1.62)), Vector((0, 0, -1)), .4)[0] or Vector((x, 0, 1.45))
        yt = top.y
        for z in (1.37, 1.41): path.append((x, back(z, x) + .008, z))
        for y in (.055, .02, -.02, -.05):
            h = tree.ray_cast(Vector((x, y, 1.62)), Vector((0, 0, -1)), .5)[0]
            path.append((x, y, (h.z if h else 1.44) + .009))
        for z in (1.38, 1.34, 1.30, 1.27): path.append((x * 1.04, -front(z, x * 1.04) - .008, z))
        for _ in range(3):
            path = [path[0]] + [tuple(max(b, (a + 2 * b + c) / 4) if k == 2 else (a + 2 * b + c) / 4 for k, (a, b, c) in enumerate(zip(path[i - 1], path[i], path[i + 1]))) for i in range(1, len(path) - 1)] + [path[-1]]
        rings = []
        for i, q in enumerate(path):
            t = (Vector(path[min(i + 1, len(path) - 1)]) - Vector(path[max(i - 1, 0)])).normalized()
            rings.append((q, .024, .006, B.near(q), (1, 0, 0), t.cross(Vector((1, 0, 0)))))
        M.loft(rings, "bag2", 10, .6)
    H = {"head": 1}
    if p.get("soldier"):
        soldier_rifle(M)
        soldier_gear(M, B, p, full, trunk, front, back, band)
        return M
    ey = (B.J["Head"][1])
    tree0, tree = tree, full
    crown = max(v.z for v in [tree.ray_cast(Vector((0, y, 2.2)), Vector((0, 0, -1)), 1)[0] or Vector((0, 0, 0)) for y in (-.02, 0, .02, .04)])
    B.crown = crown
    def scalp(ax, el, out=0.0):
        """a point on the head: ax degrees round from the back (+ to the left), el degrees up"""
        a, e = math.radians(ax), math.radians(el)
        c = Vector((0, .012, crown - .098))
        d = Vector((math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e)))
        h = tree.ray_cast(c + d * .4, -d, .4)[0]
        return (h if h else c + d * .1) + d * out, d
    if p["hair"] == "braids":
        # cornrows over the head that hang loose at the back
        for i in range(17):
            ph = math.radians(-66 + 132 * i / 16); ax = math.degrees(ph)
            pts = []
            c = Vector((0, .012, crown - .098))
            for k in range(9):
                t = math.radians(52 + 116 * k / 8 + 14 * abs(ph))
                d = Vector((math.sin(ph), -math.cos(ph) * math.cos(t), math.cos(ph) * math.sin(t)))
                h = tree.ray_cast(c + d * .4, -d, .4)[0]
                pts.append((h or c + d * .1) + d * .004)
            rr = [.0050] + [.0072] * 8
            end = pts[-1]
            ln = .25 - .05 * abs(ax) / 78
            for k in range(1, 6):
                t = k / 5
                pts.append(Vector((end.x * (1 + .08 * t), max(end.y, .055) + .018 * math.sin(math.pi * t) + (.02 if abs(ax) < 40 else .006), end.z - ln * t))); rr.append(.0075 - .0025 * t)
            M.tube(pts, rr, H, "hair", 6)
        M.tube([scalp(-80, 4, .012)[0], scalp(-40, 2, .020)[0], scalp(0, 0, .022)[0], scalp(40, 2, .020)[0], scalp(80, 4, .012)[0]], [.006] * 5, H, "top", 6)
    elif p["hair"] == "puff":
        q, d = scalp(0, 58, .042)
        rng = np.random.default_rng(4)
        f0 = len(M.v)
        M.ball(q, (.074, .070, .062), H, "hair", 26, 18)
        for i in range(f0, len(M.v)):
            v = Vector(M.v[i]); r = (v - q)
            M.v[i] = tuple(q + r * (1 + rng.uniform(-.05, .07)))
        q2, _ = scalp(0, 58, .004)
        M.loft([(q2 - d * .006, .050, .050, H, d.orthogonal(), d.cross(d.orthogonal())), (q2 + d * .012, .046, .046, H, d.orthogonal(), d.cross(d.orthogonal()))], "top", 18)
    if p.get("glasses"):
        e = {s: B.eye(s) for s in (1, -1)}
        for s in (1, -1):
            c = e[s]; y = c.y - .021
            pts = [(c.x + .0225 * math.cos(a) * s, y + .006 * (1 + math.cos(a)) * .5, c.z - .001 + .0175 * math.sin(a)) for a in [2 * math.pi * i / 20 for i in range(21)]]
            M.tube(pts, [.0016] * 21, H, "dark", 5)
            M.tube([(c.x + .0225 * s, y + .006, c.z + .003), (.074 * s, y + .045, c.z + .003), (.078 * s, y + .105, c.z + .001)], [.0016] * 3, H, "dark", 5)
        M.tube([(-e[1].x + .0225, e[1].y - .021, e[1].z + .003), (0, e[1].y - .024, e[1].z + .005), (e[1].x - .0225, e[1].y - .021, e[1].z + .003)], [.0015] * 3, H, "dark", 5)
    if p.get("tie"):
        zs = [1.440, 1.40, 1.36, 1.32, 1.285]
        M.box((0, -front(1.435, 0) - .006, 1.432), (.030, .018, .028), {"chest": .9, "neck": .1}, "tie", .4, (-30, 0, 0))
        M.loft([((0, -front(z, 0) - .005, z), w_, .004, {"chest": 1}, (1, 0, 0), (0, 1, 0)) for z, w_ in zip(zs[::-1], (.026, .025, .022, .018, .013))], "tie", 8, .6)
    return M

def soldier_gear(M, B, p, full, trunk, front, back, band):
    """Helmet, goggles, face scarf and a chest plate for the enemy."""
    H = {"head": 1}
    crown = max((full.ray_cast(Vector((0, y, 2.2)), Vector((0, 0, -1)), 1)[0] or Vector()).z for y in (-.02, 0, .02, .04))
    c = Vector((0, .008, crown - .10))
    cf = lambda a: (1 + math.cos(a)) / 2                     # 1 in front, 0 behind
    def shell(els, gap, mat, sides=36, wt=lambda e: H, squash=1.0):
        """a skin round the head: els(azimuth) gives the lowest and highest angle there"""
        rows, vs, ws = 9, [], []
        for j in range(rows):
            for i in range(sides):
                a = 2 * math.pi * i / sides                  # 0 = the front
                lo, hi = els(a); e = math.radians(lo + (hi - lo) * j / (rows - 1))
                d = Vector((math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)))
                h = full.ray_cast(c + d * .4, -d, .39)[0]
                r = min((h - c).length, .112 + .055 * cf(a)) if h else .1
                vs.append((r, d)); ws.append(wt(math.degrees(e)))
        raw = list(vs)
        for _ in range(2):                                  # smooth over ears and nose
            vs = [(sum(vs[jj * sides + (i + k) % sides][0] for k in (-1, 0, 1) for jj in (max(j - 1, 0), j, min(j + 1, rows - 1))) / 9, vs[j * sides + i][1]) for j in range(rows) for i in range(sides)]
        vs = [(max(r, q[0]), d) for (r, d), q in zip(vs, raw)]
        out = [tuple(c + d * (r + gap)) for r, d in vs] + [tuple(c + d * (r + gap - .010)) for r, d in vs]
        f = []; n = rows * sides
        for j in range(rows - 1):
            for i in range(sides):
                k = (i + 1) % sides
                f.append([j * sides + i, j * sides + k, (j + 1) * sides + k, (j + 1) * sides + i])
        for i in range(sides):
            k = (i + 1) % sides
            f.append([n + i, n + k, k, i]); t = (rows - 1) * sides
            f.append([t + i, t + k, n + t + k, n + t + i])
        M.add(out, ws + ws, f, mat, True)
    shell(lambda a: (27 * cf(a) ** 2 - 12 * abs(math.sin(a)) - 14 * (1 - cf(a)), 89.5), .024, "helmet", 44)
    shell(lambda a: (29 * cf(a) ** 2 - 12 * abs(math.sin(a)) - 14 * (1 - cf(a)), 33 * cf(a) ** 2 - 8 * abs(math.sin(a)) - 9 * (1 - cf(a))), .031, "helmet", 44)
    shell(lambda a: (-66 + 4 * cf(a), -9 - 12 * abs(math.sin(a)) - 6 * (1 - cf(a))), .009, "scarf", 36, lambda e: {"head": max(0, min(1, (e + 66) / 26)), "neck": 1 - max(0, min(1, (e + 66) / 26))})
    q = full.ray_cast(c + Vector((0, -.4, .20)), Vector((0, 1, -.18)).normalized(), .5)[0] or c
    for s in (1, -1):
        M.box((.036 * s, c.y - .128, c.z + .072), (.066, .030, .042), H, "lens", .45, (0, 0, 14 * s))
    M.box((0, c.y - .120, c.z + .072), (.150, .026, .052), H, "gear", .45)
    # plate carrier over the shirt
    for sgn, y0 in ((-1, front(1.33, 0)), (1, back(1.33, 0))):
        M.box((0, sgn * (y0 + .016), 1.325), (.255, .030, .240), {"chest": 1}, "rig", .4)
    M.box((.085, -front(1.36, .085) - .040, 1.365), (.060, .030, .085), {"chest": 1}, "gear", .35)
    M.tube([(.105, -front(1.36, .085) - .036, 1.40), (.112, -front(1.36, .085) - .030, 1.52)], [.0035, .0025], {"chest": 1}, "gear", 6)

def soldier_rifle(M):
    """the enemy's rifle, part of the mesh and moved by the gun bone; returns where its barrel ends"""
    vs, fs, mt, cur = [], [], [], ""
    for line in open(os.path.join(ms.GUNS, "AssaultRifle_1_obj.txt")):
        q = line.split()
        if not q: continue
        if q[0] == "v": vs.append([float(a) for a in q[1:4]])
        elif q[0] == "usemtl": cur = q[1]
        elif q[0] == "f": fs.append([int(a.split("/")[0]) - 1 for a in q[1:]]); mt.append(cur)
    k = .85 / (max(v[0] for v in vs) - min(v[0] for v in vs))
    P = [tuple(ms.GUN + Vector((-v[2] * k, -v[0] * k, v[1] * k))) for v in vs]
    for name in sorted(set(mt)):
        M.add(P, [{"gun": 1}] * len(P), [f for f, m in zip(fs, mt) if m == name], "rifle_" + name, False)
    return min(P, key=lambda q: q[1])

def rifle_materials():
    out, cur = {}, None
    for line in open(os.path.join(ms.GUNS, "AssaultRifle_1_mtl.txt")):
        q = line.split()
        if q and q[0] == "newmtl": cur = q[1]
        elif q and q[0] == "Kd": out["rifle_" + cur] = ms.material("M_Soldier_Rifle_" + cur, tuple(float(a) for a in q[1:4]), .5)
    return out

def eye(self, s):
    J = self.J
    q = mh.proxy(self.v, "eyes", "high-poly")
    P, _ = self.pose(q["P"], q["J"], q["W"])
    return Vector(P[P[:, 0] * s > 0].mean(0))
Body.eye = eye
def near(self, q):
    d = np.linalg.norm(self.SP - np.array(q), axis=1); i = np.argsort(d)[:6]
    o = {}
    for k in i:
        for b, x in self.SW[k].items(): o[b] = o.get(b, 0) + x / 6
    return dict(sorted(o.items(), key=lambda e: -e[1])[:4])
Body.near = near


def assemble(n, parts, mats, M, p, old):
    V, WT, F, MI, UV, SM = [], [], [], [], [], []
    names = []
    def mi(k):
        if k not in names: names.append(k)
        return names.index(k)
    for q in parts:
        b = len(V); V += [tuple(x) for x in q.P]; WT += q.W
        k = mi(q.mat)
        hand = [max(w, key=w.get).startswith("hand_") for w in q.W] if q.mat == "Skin" else None
        for t, u in zip(q.T, q.UV):
            F.append([b + int(i) for i in t]); UV.append(u); SM.append(True); MI.append(k)
    b = len(V); V += M.v; WT += M.w
    for f, m, s in zip(M.f, M.m, M.s):
        F.append([b + i for i in f]); UV.append([(0, 0)] * len(f)); SM.append(s); MI.append(mi(m))
    me = bpy.data.meshes.new("LegonStudent%d" % n); me.from_pydata(V, [], F)
    flat = ms.materials_for(old, n); flat["tie"] = ms.material("M_Student%d_Tie" % n, NAVY, .7)
    flat["hair"] = ms.material("M_Student%d_Braid" % n, (.010, .008, .007), .8); flat["top"] = ms.material("M_Student%d_Band" % n, p["top"] if p["hair"] != "puff" else GOLD, .9)
    if p.get("soldier"):
        g = lambda k, c, r=.85: ms.material("M_Soldier_" + k, c, r)
        flat.update(rifle_materials())
        flat.update(rig=g("Rig", (.060, .055, .034)), rig2=g("Rig2", (.045, .042, .027)), gear=g("Gear", (.018, .018, .017)), bag=g("Bag", (.050, .050, .030)), bag2=g("Bag2", (.038, .038, .024)),
                    helmet=g("Helmet", (.070, .074, .042)), scarf=g("Scarf", (.120, .100, .062), .95), lens=g("Lens", (.010, .012, .015), .12), glove=g("Glove", (.020, .019, .017)))
    for k in names:
        me.materials.append(mat_tex(("S%d_%s" % (n, k)) if n < 5 else "E_" + k, *mats[k]) if k in mats else flat[k])
    lay = me.uv_layers.new(name="UV")
    i = 0
    for pl, m, s, u in zip(me.polygons, MI, SM, UV):
        pl.material_index = m; pl.use_smooth = s
        for li, q in zip(pl.loop_indices, u): lay.data[li].uv = (q[0], 1 - q[1])
    ob = bpy.data.objects.new("LegonStudent%d" % n, me); bpy.context.scene.collection.objects.link(ob)
    print("student", n, "tris", sum(len(f) - 2 for f in F), "materials", names)
    return ob, WT


class Shim:
    """lets make_student.make_student() run unchanged with the refined body"""
    def __init__(self, n): self.n = n
    def to_object(self, name, _):
        p, old, parts, mats, M = build(self.n)
        ob, w = assemble(self.n, parts, mats, M, p, old)
        ms.CURRENT["w"] = w
        return ob

# the elbow and wrist where a real arm has them
def joints():
    B = []
    for n, par, h, t in ms.BONES:
        h, t = list(h), list(t)
        s = 1 if n.endswith("_l") else -1
        if n.startswith("upperarm"): t[2] = 1.142
        if n.startswith("lowerarm"): h[2], t[2] = 1.142, .860
        if n.startswith("hand_"): h[2], t[2] = .860, .760
        if n == "head": h[2] = 1.545
        B.append((n, par, tuple(h), tuple(t)))
    return B
ms.BONES[:] = joints()

def soldier_setup():
    """The enemy shares the students' skeleton and clips, plus a Shoot clip and a muzzle bone."""
    tip = soldier_rifle(ms.Mesh())
    ms.BONES.append(("muzzle", "gun", tuple(tip), (tip[0], tip[1] - .05, tip[2])))
    ms.ORDER.append("muzzle")
    base = ms.make_clips
    def clips(R):
        base(R)
        R.clear(); R.hold("rifle")
        for f, k in ((0, 0), (1, 1), (3, .4), (6, 0)):
            R.key("pelvis", f, (0, 0, -12), (0, .006 * k, -.045))
            R.key("spine", f, (6 - 1.5 * k, 0, 12))
            R.upper(f, 0, (0, .020 * k, .004 * k), (-2.2 * k, 0, 0), lean=6)
            R.foot(0, f, (.115, -.16, .09)); R.foot(1, f, (-.125, .15, .09))
        R.bake("Shoot", 6)
        R.actions = [a for a in R.actions if a.name in ("Idle", "Walk", "Run", "Shoot", "Death")]
    ms.make_clips = clips
    ms.load_gun = lambda *a: bpy.data.objects.new("none", None)

if __name__ == "__main__":
    for x in (ms.ONLY.split(",") if ms.ONLY else ["1", "2", "3", "4", "5"]):
        n = int(x)
        if n == 5: soldier_setup()
        ms.build_body = lambda p, n=n: Shim(n)
        ms.STUDENTS += [ms.STUDENTS[0]] * (n - len(ms.STUDENTS))
        ms.make_student(n)
        if n == 5: os.replace(os.path.join(OUT, "LegonStudent5.fbx"), os.path.join(OUT, "LegonSoldier.fbx"))
