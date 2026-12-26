"""
Legon Ops - what you see in first person: the students' own arms holding each weapon, and the weapons with bevelled
edges, worn metal and parts that move (magazine, pump, slide).

    python3 make_viewmodel.py -- <guns_folder> <output_folder>        (bpy, numpy; needs refine_students.py beside it)

Everything is in the weapon's own space: +X along the barrel, +Y to the player's left, +Z up, metres, origin at the grip.
The fingers are not posed by hand: each joint closes until the finger touches the weapon.
"""
import math, os, sys
import numpy as np
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, here)
import bpy, bmesh
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree
import refine_students as rs, mh
ms = rs.ms
GUNS, OUT = ms.GUNS, ms.OUT
rad = math.radians
cm = lambda f, r, u: np.array([f, -r, u]) / 100                 # forward, right, up in centimetres
unit = lambda v: np.array(v, float) / np.linalg.norm(v)

GUN = {
    "Rifle": dict(src="AssaultRifle2_1", length=.78, drop=[7], move={"Mag": [3]}, sight=14.9),
    "Shotgun": dict(src="Shotgun_1", length=.82, drop=[7], move={"Pump": [0]}, sight=6.9),
    "Pistol": dict(src="Pistol_1", length=.20, drop=[], move={"Slide": [0, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18]}, sight=8.35),
}
# the wrist (cm), the way the back of the hand points, the way the palm faces, the elbow, limits for the fingers
R_, L_ = "Right", "Left"
HOLD = {
    "Rifle": {
        R_: dict(wrist=(-7.6, 1.6, 3.6), f=(.93, .13, -.34), p=(.10, -1, .06), elbow=(-30, 13, -13), index=(16, 40, 22), thumb=(.80, -.52, -.18)),
        L_: dict(wrist=(15.5, -5.6, 3.2), f=(.78, .60, .20), p=(-.10, .22, 1), elbow=(-6, -17, -13), least=.22, index=None, thumb=(.80, -.30, .75))},
    "Shotgun": {
        R_: dict(wrist=(-9.6, 1.6, -.4), f=(.95, .10, -.30), p=(.10, -1, -.12), elbow=(-32, 12, -15), index=(14, 34, 22), thumb=(.62, -.78, -.05)),
        L_: dict(wrist=(25.5, -5.6, -5.6), f=(.78, .60, .20), p=(-.10, .22, 1), elbow=(3, -18, -21), least=.22, index=(34, 62, 40), thumb=(.80, -.30, .75))},
    "Pistol": {
        R_: dict(wrist=(-8.6, 1.2, 1.2), f=(.95, .16, -.24), p=(.10, -1, .04), elbow=(-31, 10, -11), index=(14, 44, 26), thumb=(.92, -.36, .05)),
        L_: dict(wrist=(-6.8, -4.6, -2.6), f=(.90, .30, -.05), p=(.18, 1, .16), elbow=(-28, -15, -13), least=.62, index=None, thumb=(.95, .05, .22))},
}


# ------------------------------------------------------------------------------------------------ weapons
def metal(name, rgb, rough, metallic):
    m = ms.material(name, rgb, rough); m.node_tree.nodes["Principled BSDF"].inputs["Metallic"].default_value = metallic
    return m

def box(bm, lo, hi, mat):
    v = [bm.verts.new((x, y, z)) for z in (lo[2], hi[2]) for x, y in ((lo[0], lo[1]), (hi[0], lo[1]), (hi[0], hi[1]), (lo[0], hi[1]))]
    for f in ((3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)): bm.faces.new([v[i] for i in f]).material_index = mat

LOOKS = {   # colour, roughness, metallic for the pack's own material names
    "Main": ("Receiver", (.052, .056, .062), .46, .55), "MainDark": ("Polymer", (.030, .031, .034), .62, 0), "MainLight": ("Lower", (.066, .070, .078), .42, .6),
    "LightMetal": ("Steel", (.170, .175, .185), .36, .85), "Metal": ("Lower", (.095, .098, .102), .42, .7), "DarkMetal": ("Barrel", (.052, .053, .056), .38, .8),
    "Black": ("Polymer", (.034, .034, .036), .60, .1), "Black2": ("Polymer", (.024, .024, .026), .6, .1), "DarkWood": ("Grip", (.052, .030, .018), .62, 0)}

def weapon(kind):
    """the parts of a weapon as {part: object}, bevelled and shaded"""
    g = GUN[kind]; p = os.path.join(OUT, g["src"])
    for e in ("obj", "mtl"):
        with open("%s.%s" % (p, e), "w") as o: o.write(open(os.path.join(GUNS, "%s_%s.txt" % (g["src"], e))).read())
    bpy.ops.object.select_all(action="DESELECT")
    bpy.ops.wm.obj_import(filepath=p + ".obj", forward_axis="NEGATIVE_Z", up_axis="Y")
    o = bpy.context.selected_objects[0]; bpy.context.view_layer.objects.active = o
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    xs = [v.co.x for v in o.data.vertices]; k = g["length"] / (max(xs) - min(xs))
    for v in o.data.vertices: v.co *= k
    bpy.ops.object.mode_set(mode="EDIT"); bpy.ops.mesh.select_all(action="SELECT"); bpy.ops.mesh.remove_doubles(threshold=.00004)
    bpy.ops.mesh.separate(type="LOOSE"); bpy.ops.object.mode_set(mode="OBJECT")
    P = sorted(bpy.context.selected_objects, key=lambda q: -len(q.data.polygons))
    groups = {"Body": []}
    for i, q in enumerate(P):
        if i in g["drop"]: bpy.data.objects.remove(q); continue
        if kind == "Rifle" and i == 5:                          # the front sight folded down, out of the red dot's view
            z0 = min(v.co.z for v in q.data.vertices)
            for v in q.data.vertices: v.co.z = z0 + (v.co.z - z0) * .46
        groups.setdefault(next((n for n, l in g["move"].items() if i in l), "Body"), []).append(q)
    out = {}
    if kind == "Rifle": groups["Body"] += [red_dot(), details()]
    if kind == "Pistol": groups["Mag"] = [pistol_mag()]
    for part, obs in groups.items():
        bpy.ops.object.select_all(action="DESELECT")
        for q in obs: q.select_set(True)
        bpy.context.view_layer.objects.active = obs[0]
        if len(obs) > 1: bpy.ops.object.join()
        q = bpy.context.view_layer.objects.active; q.name = "LegonGun_%s_%s" % (kind, part)
        me = q.data
        for i, m in enumerate(me.materials):
            b = m.name.split(".")[0]
            if b in LOOKS: n, c, r, t = LOOKS[b]; me.materials[i] = bpy.data.materials.get("G_%s_%s" % (kind, n)) or metal("G_%s_%s" % (kind, n), c, r, t)
        me.materials.append(bpy.data.materials.get("G_Edge") or metal("G_Edge", (.30, .31, .33), .30, .9))
        for f in me.polygons: f.use_smooth = True
        w = q.modifiers.new("Bevel", "BEVEL"); w.width, w.segments, w.limit_method, w.angle_limit = (.0011 if kind != "Pistol" else .0008), 2, "ANGLE", rad(28)
        w.material = len(me.materials) - 1; w.harden_normals = True; w.use_clamp_overlap = True
        n = q.modifiers.new("Normals", "WEIGHTED_NORMAL"); n.keep_sharp = True; n.weight = 80
        with bpy.context.temp_override(object=q, active_object=q, selected_objects=[q]):
            for x in list(q.modifiers): bpy.ops.object.modifier_apply(modifier=x.name)
        for l in [l.name for l in q.data.uv_layers]: q.data.uv_layers.remove(q.data.uv_layers[l])
        box_uv(q); out[part] = q
    return out

def red_dot():
    """an open reflex sight on the rail; its window is centred on the sight line"""
    bm = bmesh.new(); z = GUN["Rifle"]["sight"] / 100; b = .116
    box(bm, (-.002, -.0115, b - .002), (.050, .0115, b + .007), 0)             # rail clamp
    box(bm, (.004, -.0145, b + .007), (.046, .0145, z - .0155), 0)             # body
    for s in (1, -1):
        box(bm, (.030, s * .0170 - .0014, z - .0155), (.042, s * .0170 + .0014, z + .0135), 0)
    box(bm, (.030, -.0184, z + .0135), (.042, .0184, z + .0165), 0)            # hood
    box(bm, (.012, -.0175, b + .008), (.022, -.0140, b + .0155), 1); box(bm, (.030, -.0184, z - .0185), (.042, .0184, z - .0150), 0)             # knob
    me = bpy.data.meshes.new("Dot"); bm.normal_update(); bm.to_mesh(me)
    me.materials.append(bpy.data.materials.get("G_Rifle_Polymer") or metal("G_Rifle_Polymer", *LOOKS["MainDark"][1:])); me.materials.append(metal("G_Rifle_Knob", (.40, .24, .03), .5, .4))
    o = bpy.data.objects.new("Dot", me); bpy.context.scene.collection.objects.link(o)
    return o

def details():
    """what a plain receiver lacks: charging handle, bolt catch, forward assist, pins, a gold band and ribs on the magazine"""
    bm = bmesh.new(); mm = lambda *v: tuple(x / 100 for x in v)
    box(bm, mm(-3.6, -1.05, 10.2), mm(-2.0, 1.05, 11.2), 0); box(bm, mm(-3.9, -1.9, 10.3), mm(-3.2, 1.9, 11.0), 0)      # charging handle
    for x in (.6, 7.4, 13.6):
        for y in (1, -1): box(bm, mm(x, *sorted((y * 1.75, y * 2.12))[:1], 5.6), mm(x + .8, sorted((y * 1.75, y * 2.12))[1], 6.4), 1)
    box(bm, mm(9.6, 1.75, 6.2), mm(10.9, 2.25, 7.6), 1)                                                                   # bolt catch
    box(bm, mm(2.0, -2.5, 8.2), mm(3.6, -1.7, 9.4), 1)                                                                    # forward assist
    box(bm, mm(24.2, -1.0, 6.75), mm(30.5, 1.0, 7.3), 0)                                                                  # rail under the handguard
    me = bpy.data.meshes.new("Det"); bm.normal_update(); bm.to_mesh(me)
    for n, l in (("Polymer", "MainDark"), ("Steel", "LightMetal")): me.materials.append(bpy.data.materials.get("G_Rifle_" + n) or metal("G_Rifle_" + n, *LOOKS[l][1:]))
    o = bpy.data.objects.new("Det", me); bpy.context.scene.collection.objects.link(o)
    return o

def box_uv(o, size=.12):
    """flat box mapping for the wear texture"""
    me = o.data; lay = me.uv_layers.get("UV") or me.uv_layers.new(name="UV")
    for f in me.polygons:
        a = max(range(3), key=lambda i: abs(f.normal[i])); u, v = [(1, 2), (0, 2), (0, 1)][a]
        for l in f.loop_indices: c = me.vertices[me.loops[l].vertex_index].co; lay.data[l].uv = (c[u] / size, c[v] / size)

def pistol_mag():
    bm = bmesh.new(); box(bm, (-.0165, -.0095, -.047), (.0125, .0095, .030), 0); box(bm, (-.0200, -.0125, -.0520), (.0150, .0125, -.0465), 1)
    for v in bm.verts: v.co.x += (v.co.z + .005) * .26           # leans like the grip
    me = bpy.data.meshes.new("PMag"); bm.normal_update(); bm.to_mesh(me)
    me.materials.append(metal("G_Pistol_Steel", *LOOKS["Metal"][1:])); me.materials.append(metal("G_Pistol_Base", *LOOKS["Black2"][1:]))
    o = bpy.data.objects.new("PMag", me); bpy.context.scene.collection.objects.link(o)
    return o

def tree_of(obs):
    V, F = [], []
    for o in obs:
        b = len(V); V += [o.matrix_world @ v.co for v in o.data.vertices]; F += [[b + i for i in f.vertices] for f in o.data.polygons]
    return BVHTree.FromPolygons(V, F)


# ------------------------------------------------------------------------------------------------ arms
FING = ("Index", "Middle", "Ring", "Pinky", "Thumb")
class Arms(rs.Body):
    """the student's body, of which only the arms are used, bent round a weapon"""
    def solve(self):
        g = mh.glb("body.glb.gz"); self.mi = g["_MH"][:, 0].astype(int)
        self.jo, self.we = g["JOINTS_0"].astype(int), g["WEIGHTS_0"] / g["WEIGHTS_0"].sum(1, keepdims=True)
        self.raw = (mh.to_blender(self.v[self.mi]) - self.o) * self.k
        self.T = {n: (np.eye(3), self.J[n], self.J[n]) for n in rs.NAMES}
        self.id = {n: i for i, n in enumerate(rs.NAMES)}

    def put(self, idx):
        out = np.zeros((len(idx), 3))
        for c in range(4):
            for j in np.unique(self.jo[idx, c]):
                m = (self.jo[idx, c] == j) & (self.we[idx, c] > 0)
                if m.any():
                    R, a, b = self.T[rs.NAMES[j]]; out[m] += self.we[idx][m, c:c + 1] * ((self.raw[idx][m] - a) @ R.T + b)
        return out

    def of(self, names, least=.5):
        s = np.zeros(len(self.jo))
        for n in names: s += (self.we * (self.jo == self.id[n])).sum(1)
        return np.where(s > least)[0]

    def frame(self, S):
        J = self.J; w = J[S + "Hand"]
        f = unit(J[S + "HandMiddle1"] - w); a = J[S + "HandIndex1"] - J[S + "HandPinky1"]; a = unit(a - f * (a @ f))
        p = np.cross(f, a) * (1 if S == "Right" else -1)
        th = J[S + "HandThumb2"] - (w + J[S + "HandMiddle1"]) / 2
        if p @ th < 0: p = -p
        return w, f, p

    def grip(self, S, h, tree):
        J, T = self.J, self.T
        w0, f0, p0 = self.frame(S)
        f1 = unit(cm(*h["f"])); p1 = cm(*h["p"]); p1 = unit(p1 - f1 * (p1 @ f1))
        H = np.column_stack([f1, p1, np.cross(f1, p1)]) @ np.column_stack([f0, p0, np.cross(f0, p0)]).T
        near = lambda idx: min(((Vector(q) - n[0]).dot(n[1]) if n[0] else 9) for q in self.put(idx) for n in [tree.find_nearest(Vector(q))])
        palm = self.of([S + "Hand"], .7); wrist = cm(*h["wrist"])
        def place(at):
            T[S + "Hand"] = (H, w0, at)
            for fg in FING:
                for i in (1, 2, 3): n = "%sHand%s%d" % (S, fg, i); T[n] = (H, w0, at)
        place(wrist)
        for _ in range(60):                                     # the palm moves in until it lies on the weapon
            d = near(palm)
            if abs(d - .0006) < .0004: break
            wrist = wrist + p1 * float(np.clip(d - .0006, -.004, .004)) * .8; place(wrist)
        curl = np.cross(f1, p1)
        pos = {}
        def chain(fg, ang, base):
            prev, R = None, base
            for i in (1, 2, 3):
                n = "%sHand%s%d" % (S, fg, i)
                at = wrist + H @ (J[n] - w0) if i == 1 else pos[prev] + R @ (J[n] - J[prev])
                R = np.array(Matrix.Rotation(rad(ang[i - 1]), 3, Vector(axis[fg]))) @ R
                pos[n] = at; T[n] = (R, J[n], at); prev = n
        axis, base = {}, {}
        for fg in FING:
            if fg != "Thumb": axis[fg], base[fg] = curl, H
            else:
                d0 = H @ unit(J[S + "HandThumb3"] - J[S + "HandThumb1"]); d1 = unit(cm(*h["thumb"]))
                q = Vector(d0).rotation_difference(Vector(d1)); base[fg] = np.array(q.to_matrix()) @ H
                a = np.cross(d1, h.get("press", -p1 * 0 + (np.array(wrist + f1 * .06 + p1 * .02) - (wrist + H @ (J[S + "HandThumb1"] - w0))))); axis[fg] = unit(a)
        seg = {(fg, i): self.of(["%sHand%s%d" % (S, fg, j) for j in range(i, 4)], .55) for fg in FING for i in (1, 2, 3)}
        res = {}
        touch = lambda fg, i: near(seg[(fg, i)]) < -.0004
        cap = 1.0
        for fg in FING:
            if fg == "Index" and h.get("index"): ang = list(h["index"]); chain(fg, ang, base[fg]); res[fg] = ang; continue
            full = np.array((72, 84, 48) if fg != "Thumb" else (22, 34, 40), float); t = -.30
            while t < cap:                                      # all joints close together, as a hand does
                chain(fg, t * full, base[fg])
                if touch(fg, 1): t -= .04; break
                t += .04
            t = min(max(t, h.get('least', .30) if fg != 'Thumb' else -.2), cap)
            if fg not in ("Thumb",): cap = min(1.0, max(t, 0) + .16)
            ang = list(t * full); chain(fg, ang, base[fg])
            for i, more in ((1, 34), (2, 26)):                  # then the outer joints wrap on
                k = 0
                while k < more and ang[i] < (88, 60)[i - 1]:
                    ang[i] += 2; k += 2; chain(fg, ang, base[fg])
                    if touch(fg, i + 1): ang[i] -= 2; break
                chain(fg, ang, base[fg])
            res[fg] = [int(x) for x in ang]
        # the forearm to the elbow, rolled with the hand; the upper arm carries on behind
        e = cm(*h["elbow"]); d = unit(wrist - e); f_raw = unit(J[S + "Hand"] - J[S + "ForeArm"])
        Rf = np.array(Vector(H @ f_raw).rotation_difference(Vector(d)).to_matrix()) @ H
        ln = np.linalg.norm(J[S + "Hand"] - J[S + "ForeArm"]); e = wrist - d * ln
        T[S + "ForeArm"] = (Rf, J[S + "ForeArm"], e)
        up = unit(J[S + "ForeArm"] - J[S + "Arm"]); dn = unit(d * .75 + np.array([0, 0, .35]))
        Ru = np.array(Vector(Rf @ up).rotation_difference(Vector(dn)).to_matrix()) @ Rf
        T[S + "Arm"] = (Ru, J[S + "ForeArm"], e)
        print("   ", S, "wrist", np.round(wrist * 100, 1), {k: tuple(v) for k, v in res.items()})

    def pose(self, raw, jo, we):
        p = (mh.to_blender(raw) - self.o) * self.k
        ok = np.array([any(q in n for q in ("Hand", "ForeArm", "LeftArm", "RightArm")) for n in rs.NAMES]); w2 = we * ok[jo]
        we = np.where(w2.sum(1, keepdims=True) > .05, w2, we); we = we / we.sum(1, keepdims=True); out = np.zeros_like(p)
        for c in range(4):
            for j in np.unique(jo[:, c]):
                m = (jo[:, c] == j) & (we[:, c] > 0)
                if m.any(): R, a, b = self.T[rs.NAMES[j]]; out[m] += we[m, c:c + 1] * ((p[m] - a) @ R.T + b)
        W = [{rs.NAMES[jo[i, c]]: float(we[i, c]) for c in range(4) if we[i, c] > .004} for i in range(len(p))]
        return out, W


def arm_objects(n, B, tag):
    """the two arms as objects: skin (smoother than the body) and, for long sleeves, the shirt's own sleeve"""
    p = rs.LOOK[n]; hide = set(); made = {}
    P, W, T, UV, man = rs.piece(B, "clothes", p["suit"])
    for a, b in man["deleteVerts"]: hide.update(range(a, b + 1))
    cloth = (P, W, T, UV)
    P, W, T, UV, mi = rs.body_part(B)
    T = np.array([t for t in T if not all(mi[i] in hide for i in t)]); skin = (P, W, T, UV)
    for S in (R_, L_):
        obs = []
        low = lambda w: sum(x for k, x in w.items() if k.startswith(S) and ("Hand" in k or "ForeArm" in k))
        for kind, (P, W, T, UV) in (("Skin", skin), ("Cloth", cloth)):
            inn = np.array([low(w) > .30 for w in W]); t = T[inn[T].all(1)]
            if len(t) == 0: continue
            used = np.unique(t); re = -np.ones(len(P), int); re[used] = range(len(used))
            Pp, _, Tt, Uu = rs.weld(P[used], [W[i] for i in used], re[t], UV[used])
            me = bpy.data.meshes.new(kind); me.from_pydata([tuple(q) for q in Pp], [], [list(map(int, q)) for q in Tt])
            lay = me.uv_layers.new(name="UV"); fl = Uu.reshape(-1, 2)
            i = 0
            for f in me.polygons:
                f.use_smooth = True
                for l in f.loop_indices: lay.data[l].uv = (fl[i][0], 1 - fl[i][1]); i += 1
            me.materials.append(bpy.data.materials.get("V%d_%s" % (n, kind)) or rs.mat_tex("V%d_%s" % (n, kind), os.path.join(rs.TEX, "T_LOS%d_%s.png" % (n, kind)), .5 if kind == "Skin" else .9))
            o = bpy.data.objects.new(kind, me); bpy.context.scene.collection.objects.link(o); obs.append(o)
            if kind == "Skin":
                m = o.modifiers.new("Smooth", "SUBSURF"); m.levels = m.render_levels = 1; m.uv_smooth = "PRESERVE_BOUNDARIES"
                with bpy.context.temp_override(object=o, active_object=o, selected_objects=[o]): bpy.ops.object.modifier_apply(modifier=m.name)
        bpy.ops.object.select_all(action="DESELECT")
        for o in obs: o.select_set(True)
        bpy.context.view_layer.objects.active = obs[0]
        if len(obs) > 1: bpy.ops.object.join()
        o = bpy.context.view_layer.objects.active; o.name = "LegonView%d_%s_%s" % (n, tag, S[0]); made[S] = o
        print("   ", o.name, sum(len(f.vertices) - 2 for f in o.data.polygons), "triangles")
    return made


# ------------------------------------------------------------------------------------------------ build and look
VIEW = {"Rifle": ((33, 10.5, -19), (1.5, -2, 0)), "Shotgun": ((34, 10.5, -13.5), (1.5, -2, 0)), "Pistol": ((34, 7.5, -12.5), (1, -2, 0))}     # hip: where the grip is, seen from the eye; pitch, yaw, roll
VFOV = 48.0
def preview(kind, n, obs, prev, ads=False):
    sc = bpy.context.scene
    if not sc.camera:
        cam = ms.stage(sc, (1157, 613)); sc.cycles.samples = 24; cam.data.clip_start = .005; cam.data.sensor_fit = "VERTICAL"
        sc.world.node_tree.nodes["Background"].inputs[0].default_value = (.42, .55, .70, 1); sc.view_settings.view_transform = "AgX"
    cam = sc.camera; cam.data.angle_y = rad(VFOV)
    pos, rot = VIEW[kind]
    if ads: pos, rot = ({"Rifle": 17, "Shotgun": 20, "Pistol": 34}[kind], 0, -GUN[kind]["sight"]), (0, 0, 0)
    M = Matrix.Translation(cm(*pos)) @ (Matrix.Rotation(rad(-rot[1]), 4, "Z") @ Matrix.Rotation(rad(-rot[0]), 4, "Y") @ Matrix.Rotation(rad(rot[2]), 4, "X"))
    eye = Matrix(((0, 0, -1, 0), (-1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 0, 1)))           # looks along +X
    cam.matrix_world = M.inverted() @ eye
    sc.render.filepath = os.path.join(prev, "v%d_%s%s.png" % (n, kind, "_ads" if ads else "")); bpy.ops.render.render(write_still=True)
    if not ads and os.environ.get("LEGON_AROUND"):
        for nm, at in (("L", (10, -55, 12)), ("R", (6, 55, 10)), ("U", (40, -35, -30))):
            at = Vector(cm(*at)); to = Vector(cm(8, 0, 2)); cam.location = at; cam.rotation_euler = (to - at).to_track_quat("-Z", "Y").to_euler(); cam.data.angle_y = rad(40)
            sc.render.filepath = os.path.join(prev, "v%d_%s_%s.png" % (n, kind, nm)); bpy.ops.render.render(write_still=True)

def save(o):
    ms.fbx(os.path.join(OUT, "View", o.name + ".fbx"), [o], False)

if __name__ == "__main__":
    os.makedirs(os.path.join(OUT, "View"), exist_ok=True)
    prev = os.environ.get("LEGON_PREVIEW"); kinds = os.environ.get("LEGON_KIND", "Rifle,Shotgun,Pistol").split(","); who = [int(x) for x in (ms.ONLY or "1,2,3,4").split(",")]
    for kind in kinds:
        for n in who:
            print(kind, n); ms.reset(); gun = weapon(kind)
            B = Arms(rs.LOOK[n]); parts = list(gun.values())
            B.grip(R_, HOLD[kind][R_], tree_of(parts))
            if kind == "Pistol":
                r = arm_objects(n, B, "tmp"); t = tree_of(parts + [r[R_]])
                B.grip(L_, HOLD[kind][L_], t)
                for o in r.values(): bpy.data.objects.remove(o)
            else: B.grip(L_, HOLD[kind][L_], tree_of(parts))
            arms = arm_objects(n, B, kind)
            if prev:
                preview(kind, n, None, prev)
                if n == who[0]: preview(kind, n, None, prev, True)
            else:
                for o in arms.values(): save(o)
                if n == who[0]:
                    for o in gun.values(): save(o)
