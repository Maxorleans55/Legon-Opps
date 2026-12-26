"""
Legon Ops - builds the enemy soldier in Blender and exports it for Unreal.

Run in Blender (Scripting tab > Open > Run Script), or headless:
    blender --background --python make_soldier.py -- <ak_obj_path> <output.fbx>

What it makes
- A low-poly soldier (~1.8 m) in olive fatigues, plate carrier with pouches, helmet with goggles, boots,
  gloves and a small backpack, all rigidly skinned to a 22-bone skeleton.
- The CC0 AK rifle model by Quaternius on a "gun" bone, held with both hands (IK, then baked).
- Animations, in place: Idle, Walk, Run, Shoot (recoil loop), Death.
The character faces -Y in Blender (Blender's front); it is exported with Unreal's axes.
"""
import math
import sys

import bpy
from mathutils import Matrix, Vector

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
AK_OBJ = argv[0] if len(argv) > 0 else ""
OUT_FBX = argv[1] if len(argv) > 1 else "//LegonSoldier.fbx"
FPS = 30

# ------------------------------------------------------------------------------------------------ scene
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.fps = FPS
scene.unit_settings.system = "METRIC"
scene.unit_settings.scale_length = 1.0


def material(name, rgb, rough=0.8):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = (*rgb, 1.0)
    bsdf.inputs["Roughness"].default_value = rough
    m.diffuse_color = (*rgb, 1.0)
    return m


MAT = {
    "shirt": material("M_Soldier_Shirt", (0.20, 0.22, 0.13)),
    "pants": material("M_Soldier_Pants", (0.16, 0.17, 0.10)),
    "vest": material("M_Soldier_Vest", (0.27, 0.25, 0.16)),
    "dark": material("M_Soldier_Gear", (0.05, 0.05, 0.045)),
    "skin": material("M_Soldier_Skin", (0.30, 0.17, 0.10), 0.6),
    "boot": material("M_Soldier_Boots", (0.08, 0.06, 0.04)),
    "helmet": material("M_Soldier_Helmet", (0.19, 0.21, 0.12)),
    "lens": material("M_Soldier_Lens", (0.02, 0.03, 0.04), 0.2),
}

# ------------------------------------------------------------------------------------------------ skeleton
# (name, parent, head, tail). Left is +X, front is -Y, up is +Z. Metres.
BONES = [
    ("root", None, (0, 0, 0), (0, 0.25, 0)),
    ("pelvis", "root", (0, 0, 0.95), (0, 0, 1.05)),
    ("spine", "pelvis", (0, 0, 1.05), (0, 0, 1.24)),
    ("chest", "spine", (0, 0, 1.24), (0, 0, 1.44)),
    ("neck", "chest", (0, 0, 1.44), (0, 0, 1.54)),
    ("head", "neck", (0, 0, 1.54), (0, 0, 1.80)),
    ("clavicle_l", "chest", (0.04, 0, 1.40), (0.19, 0, 1.40)),
    ("upperarm_l", "clavicle_l", (0.20, 0, 1.40), (0.20, 0, 1.13)),
    ("lowerarm_l", "upperarm_l", (0.20, 0, 1.13), (0.20, 0, 0.88)),
    ("hand_l", "lowerarm_l", (0.20, 0, 0.88), (0.20, 0, 0.78)),
    ("clavicle_r", "chest", (-0.04, 0, 1.40), (-0.19, 0, 1.40)),
    ("upperarm_r", "clavicle_r", (-0.20, 0, 1.40), (-0.20, 0, 1.13)),
    ("lowerarm_r", "upperarm_r", (-0.20, 0, 1.13), (-0.20, 0, 0.88)),
    ("hand_r", "lowerarm_r", (-0.20, 0, 0.88), (-0.20, 0, 0.78)),
    ("thigh_l", "pelvis", (0.10, 0, 0.95), (0.10, 0, 0.52)),
    ("calf_l", "thigh_l", (0.10, 0, 0.52), (0.10, 0, 0.10)),
    ("foot_l", "calf_l", (0.10, 0, 0.10), (0.10, -0.15, 0.03)),
    ("thigh_r", "pelvis", (-0.10, 0, 0.95), (-0.10, 0, 0.52)),
    ("calf_r", "thigh_r", (-0.10, 0, 0.52), (-0.10, 0, 0.10)),
    ("foot_r", "calf_r", (-0.10, 0, 0.10), (-0.10, -0.15, 0.03)),
    # the rifle: held at chest height, pointing forward
    ("gun", "chest", (-0.10, -0.30, 1.27), (-0.10, -0.50, 1.27)),
    ("muzzle", "gun", (-0.10, -0.95, 1.30), (-0.10, -1.00, 1.30)),
]

arm_data = bpy.data.armatures.new("SoldierRig")
rig = bpy.data.objects.new("Armature", arm_data)   # named "Armature" so Unreal does not add an extra root bone
scene.collection.objects.link(rig)
bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode="EDIT")
for name, parent, head, tail in BONES:
    b = arm_data.edit_bones.new(name)
    b.head, b.tail = Vector(head), Vector(tail)
    b.roll = 0.0
    if parent:
        b.parent = arm_data.edit_bones[parent]
        b.use_connect = False
bpy.ops.object.mode_set(mode="OBJECT")

# ------------------------------------------------------------------------------------------------ body mesh
verts, faces, mats, groups = [], [], [], []   # groups: bone name per vertex
mat_index = {k: i for i, k in enumerate(MAT)}


def add(vs, fs, bone, mat):
    base = len(verts)
    verts.extend(vs)
    groups.extend([bone] * len(vs))
    for f in fs:
        faces.append([base + i for i in f])
        mats.append(mat_index[mat])


def box(center, size, bone, mat, bevel=0.15):
    """A box with chamfered vertical edges (bevel = fraction of the smaller side)."""
    cx, cy, cz = center
    sx, sy, sz = (s / 2 for s in size)
    c = min(sx, sy) * bevel
    ring = [(sx - c, -sy), (sx, -sy + c), (sx, sy - c), (sx - c, sy), (-sx + c, sy), (-sx, sy - c), (-sx, -sy + c), (-sx + c, -sy)]
    vs = [(cx + x, cy + y, cz - sz) for x, y in ring] + [(cx + x, cy + y, cz + sz) for x, y in ring]
    n = len(ring)
    fs = [[i, (i + 1) % n, n + (i + 1) % n, n + i] for i in range(n)]
    fs.append(list(range(n - 1, -1, -1)))
    fs.append([n + i for i in range(n)])
    add(vs, fs, bone, mat)


def limb(p0, p1, r0, r1, bone, mat, sides=8):
    """A tapered cylinder from p0 to p1."""
    p0, p1 = Vector(p0), Vector(p1)
    axis = (p1 - p0).normalized()
    ref = Vector((0, 0, 1)) if abs(axis.z) < 0.9 else Vector((1, 0, 0))
    u = axis.cross(ref).normalized()
    v = axis.cross(u).normalized()
    vs = []
    for p, r in ((p0, r0), (p1, r1)):
        for i in range(sides):
            a = 2 * math.pi * i / sides
            vs.append(tuple(p + (u * math.cos(a) + v * math.sin(a)) * r))
    fs = [[i, (i + 1) % sides, sides + (i + 1) % sides, sides + i] for i in range(sides)]
    fs.append(list(range(sides - 1, -1, -1)))
    fs.append([sides + i for i in range(sides)])
    add(vs, fs, bone, mat)


def dome(center, radii, bone, mat, rings=5, sides=10):
    """Top half of an ellipsoid (helmet)."""
    cx, cy, cz = center
    rx, ry, rz = radii
    vs = []
    for j in range(rings + 1):
        t = (math.pi / 2) * j / rings
        for i in range(sides):
            a = 2 * math.pi * i / sides
            vs.append((cx + rx * math.cos(t) * math.cos(a), cy + ry * math.cos(t) * math.sin(a), cz + rz * math.sin(t)))
    fs = []
    for j in range(rings):
        for i in range(sides):
            a, b = j * sides + i, j * sides + (i + 1) % sides
            fs.append([a, b, b + sides, a + sides])
    fs.append(list(range(sides - 1, -1, -1)))   # underside
    add(vs, fs, bone, mat)


# torso
box((0, 0, 0.99), (0.34, 0.22, 0.17), "pelvis", "pants")
box((0, 0, 1.06), (0.36, 0.24, 0.05), "pelvis", "dark")                 # belt
box((0, 0, 1.16), (0.35, 0.21, 0.2), "spine", "shirt")
box((0, 0, 1.35), (0.42, 0.24, 0.2), "chest", "shirt")
box((0, -0.005, 1.27), (0.44, 0.29, 0.33), "chest", "vest", 0.25)      # plate carrier
for x in (-0.12, 0.0, 0.12):
    box((x, -0.16, 1.19), (0.095, 0.05, 0.11), "chest", "vest", 0.3)   # magazine pouches
box((0.15, -0.155, 1.36), (0.07, 0.04, 0.08), "chest", "dark", 0.3)    # radio pouch
box((0, 0.18, 1.29), (0.3, 0.13, 0.36), "chest", "vest", 0.3)          # backpack
box((0, 0.25, 1.40), (0.22, 0.04, 0.1), "chest", "dark", 0.3)
limb((0.17, 0, 1.43), (-0.17, 0, 1.43), 0.055, 0.055, "chest", "vest")  # shoulder straps line
# head
limb((0, 0, 1.44), (0, 0, 1.56), 0.06, 0.055, "neck", "skin")
box((0, -0.005, 1.65), (0.18, 0.21, 0.22), "head", "skin", 0.3)
box((0, -0.115, 1.63), (0.04, 0.03, 0.05), "head", "skin", 0.2)       # nose
dome((0, 0, 1.70), (0.145, 0.155, 0.13), "head", "helmet")
box((0, 0, 1.70), (0.29, 0.31, 0.025), "head", "helmet", 0.4)          # helmet rim
box((0, -0.105, 1.715), (0.17, 0.03, 0.05), "head", "lens", 0.3)       # goggles on the helmet
box((0, -0.11, 1.57), (0.13, 0.02, 0.04), "head", "dark", 0.3)         # chin strap
# arms (sleeves rolled to the forearm, gloves)
for s, side in ((1, "l"), (-1, "r")):
    x = 0.2 * s
    limb((x, 0, 1.42), (x, 0, 1.12), 0.06, 0.05, "upperarm_" + side, "shirt")
    limb((x, 0, 1.13), (x, 0, 0.9), 0.045, 0.038, "lowerarm_" + side, "skin")
    box((x, -0.005, 0.84), (0.075, 0.06, 0.11), "hand_" + side, "dark", 0.3)
    box((x * 1.08, 0, 1.39), (0.13, 0.15, 0.1), "upperarm_" + side, "shirt", 0.3)   # shoulder
# legs
for s, side in ((1, "l"), (-1, "r")):
    x = 0.1 * s
    limb((x, 0, 0.96), (x, 0, 0.53), 0.085, 0.065, "thigh_" + side, "pants")
    box((x + 0.06 * s, -0.01, 0.75), (0.04, 0.1, 0.12), "thigh_" + side, "pants", 0.3)   # cargo pocket
    limb((x, 0, 0.53), (x, 0, 0.14), 0.062, 0.05, "calf_" + side, "pants")
    box((x, -0.075, 0.52), (0.1, 0.03, 0.1), "calf_" + side, "dark", 0.3)                 # knee pad
    box((x, -0.035, 0.065), (0.11, 0.27, 0.13), "foot_" + side, "boot", 0.3)
    box((x, 0.0, 0.17), (0.12, 0.13, 0.12), "calf_" + side, "boot", 0.3)                   # boot top

mesh = bpy.data.meshes.new("SoldierMesh")
mesh.from_pydata(verts, [], faces)
mesh.update()
for i, m in enumerate(mats):
    mesh.polygons[i].material_index = m
for m in MAT.values():
    mesh.materials.append(m)
body = bpy.data.objects.new("LegonSoldier", mesh)
scene.collection.objects.link(body)
for b, *_ in BONES:
    body.vertex_groups.new(name=b)
for i, g in enumerate(groups):
    body.vertex_groups[g].add([i], 1.0, "REPLACE")

# ------------------------------------------------------------------------------------------------ rifle
gun_obj = None
if AK_OBJ:
    try:
        bpy.ops.wm.obj_import(filepath=AK_OBJ)
        parts = [o for o in bpy.context.selected_objects if o.type == "MESH"]
        if parts:
            bpy.context.view_layer.objects.active = parts[0]
            if len(parts) > 1:
                bpy.ops.object.join()
            gun_obj = bpy.context.view_layer.objects.active
    except Exception as e:  # keep going without the rifle
        print("rifle import failed:", e)

if gun_obj:
    # the file's barrel is +X: turn it to -Y (forward), scale to 0.85 m and put the grip on the gun bone
    bpy.context.view_layer.objects.active = gun_obj
    gun_obj.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    xs = [v.co.x for v in gun_obj.data.vertices]
    zs = [v.co.z for v in gun_obj.data.vertices]
    length = max(xs) - min(xs)
    k = 0.85 / max(0.001, length)
    grip_x = min(xs) + length * 0.3            # roughly where the pistol grip is
    mid_z = (max(zs) + min(zs)) / 2
    for v in gun_obj.data.vertices:
        x, y, z = (v.co.x - grip_x) * k, v.co.y * k, (v.co.z - mid_z) * k
        v.co = Vector((-0.10 - y, -0.30 - x, 1.27 + z))
    gun_obj.data.update()
    for m in gun_obj.data.materials:
        if m:
            m.name = "M_Soldier_Rifle_" + m.name
    vg = gun_obj.vertex_groups.new(name="gun")
    vg.add(list(range(len(gun_obj.data.vertices))), 1.0, "REPLACE")
    # join into the body so it is one skeletal mesh
    bpy.ops.object.select_all(action="DESELECT")
    gun_obj.select_set(True)
    body.select_set(True)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.join()

# flat shading look, then skin to the rig
for p in body.data.polygons:
    p.use_smooth = False
body.parent = rig
mod = body.modifiers.new("Armature", "ARMATURE")
mod.object = rig

# ------------------------------------------------------------------------------------------------ controls
# IK on arms (hands follow the rifle) and legs (feet follow animated targets), baked into keys afterwards
def empty(name, loc, parent=None, parent_bone=None):
    e = bpy.data.objects.new(name, None)
    scene.collection.objects.link(e)
    e.location = loc
    if parent:
        e.parent = parent
        if parent_bone:
            e.parent_type = "BONE"
            e.parent_bone = parent_bone
            # keep the world position: bone parenting puts the child at the bone's tail
            bpy.context.view_layer.update()
            e.matrix_world = Matrix.Translation(loc)
    return e


bpy.context.view_layer.update()
grip_r = empty("T_hand_r", (-0.10, -0.29, 1.21), rig, "gun")
grip_l = empty("T_hand_l", (-0.08, -0.58, 1.25), rig, "gun")
pole_r = empty("P_elbow_r", (-0.55, 0.15, 1.0), rig, "chest")
pole_l = empty("P_elbow_l", (0.45, -0.25, 0.95), rig, "chest")
foot_l_t = empty("T_foot_l", (0.10, 0.0, 0.10))
foot_r_t = empty("T_foot_r", (-0.10, 0.0, 0.10))
knee_l = empty("P_knee_l", (0.12, -1.0, 0.55))
knee_r = empty("P_knee_r", (-0.12, -1.0, 0.55))


def ik(bone, target, pole, pole_angle):
    c = rig.pose.bones[bone].constraints.new("IK")
    c.target = target
    c.pole_target = pole
    c.pole_angle = pole_angle
    c.chain_count = 2
    return c


IK = [
    ik("lowerarm_r", grip_r, pole_r, math.radians(-90)),
    ik("lowerarm_l", grip_l, pole_l, math.radians(-90)),
    ik("calf_l", foot_l_t, knee_l, math.radians(-90)),
    ik("calf_r", foot_r_t, knee_r, math.radians(-90)),
]

PB = rig.pose.bones
for pb in PB:
    pb.rotation_mode = "QUATERNION"


def rest_head(bone):
    return rig.data.bones[bone].head_local.copy()


def key_fk(bone, frame, loc=None, rot_euler=None):
    """Key a bone's local offset (metres, bone space) and rotation (degrees XYZ, bone space)."""
    pb = PB[bone]
    pb.location = Vector(loc) if loc else Vector()
    pb.rotation_quaternion = (Matrix.Identity(3).to_quaternion() if rot_euler is None else
                              __import__("mathutils").Euler([math.radians(a) for a in rot_euler]).to_quaternion())
    pb.keyframe_insert("location", frame=frame)
    pb.keyframe_insert("rotation_quaternion", frame=frame)


def key_obj(obj, frame, loc):
    obj.location = loc
    obj.keyframe_insert("location", frame=frame)


def clear_all():
    for o in (rig, foot_l_t, foot_r_t):
        o.animation_data_clear()
    for pb in PB:
        pb.location = Vector()
        pb.rotation_quaternion = (1, 0, 0, 0)
    foot_l_t.location = (0.10, 0.0, 0.10)
    foot_r_t.location = (-0.10, 0.0, 0.10)


ORDER = [b for b, *_ in BONES]   # parents before children


def bake(name, frames, loop):
    """Sample the posed rig (with IK) every frame, then store plain keys in a new action."""
    mats_per_frame = []
    for f in range(frames + 1):
        scene.frame_set(f)
        bpy.context.view_layer.update()
        mats_per_frame.append({b: PB[b].matrix.copy() for b in ORDER})
    clear_all()
    for c in IK:
        c.mute = True
    action = bpy.data.actions.new(name)
    action.use_fake_user = True
    rig.animation_data_create()
    rig.animation_data.action = action
    for f, mats in enumerate(mats_per_frame):
        for b in ORDER:
            PB[b].matrix = mats[b]
            bpy.context.view_layer.update()
        for b in ORDER:
            PB[b].keyframe_insert("location", frame=f)
            PB[b].keyframe_insert("rotation_quaternion", frame=f)
    for c in IK:
        c.mute = False
    rig.animation_data.action = None
    for pb in PB:
        pb.location = Vector()
        pb.rotation_quaternion = (1, 0, 0, 0)
    print("baked", name, frames, "frames")
    return action


actions = []

# ---- Idle: breathing, a slight sway of the rifle
clear_all()
N = 60
for f in (0, 30, 60):
    up = 0.008 if f == 30 else 0.0
    key_fk("pelvis", f, (0, -0.02 - up, 0))
    key_fk("chest", f, (0, 0, 0), (2 + (1.5 if f == 30 else 0), 0, 0))
    key_fk("gun", f, (0, 0, 0), (0, 0, 1.0 if f == 30 else 0))
    key_fk("head", f, None, (-4, 0, 0))
actions.append(bake("Idle", N, True))

# ---- Walk: 1.07 s cycle, 0.6 m stride, in place
clear_all()
N = 32
for f in range(N + 1):
    t = 2 * math.pi * f / N
    for tgt, x, ph in ((foot_l_t, 0.10, 0.0), (foot_r_t, -0.10, math.pi)):
        y = -0.3 * math.cos(t + ph)            # forward/back (front is -Y)
        z = 0.10 + max(0.0, math.sin(t + ph)) * 0.11
        key_obj(tgt, f, (x, y, z))
    key_fk("pelvis", f, (0, -0.06 + 0.025 * abs(math.cos(t)), 0), (0, 0, 4 * math.cos(t)))
    key_fk("chest", f, None, (5, 0, -3 * math.cos(t)))
    key_fk("head", f, None, (-6, 0, 2 * math.cos(t)))
actions.append(bake("Walk", N, True))

# ---- Run: 0.67 s cycle, longer stride, leaning in
clear_all()
N = 20
for f in range(N + 1):
    t = 2 * math.pi * f / N
    for tgt, x, ph in ((foot_l_t, 0.10, 0.0), (foot_r_t, -0.10, math.pi)):
        y = -0.42 * math.cos(t + ph)
        z = 0.10 + max(0.0, math.sin(t + ph)) * 0.2
        key_obj(tgt, f, (x, y, z))
    key_fk("pelvis", f, (0, -0.1 + 0.04 * abs(math.cos(t)), 0), (0, 0, 6 * math.cos(t)))
    key_fk("spine", f, None, (12, 0, 0))
    key_fk("chest", f, None, (6, 0, -5 * math.cos(t)))
    key_fk("head", f, None, (-14, 0, 0))
actions.append(bake("Run", N, True))

# ---- Shoot: 0.2 s recoil loop, braced stance
clear_all()
N = 6
for f, kick in ((0, 0.0), (1, 1.0), (3, 0.4), (6, 0.0)):
    key_fk("pelvis", f, (0, -0.05, 0))
    key_fk("spine", f, None, (4 - 2 * kick, 0, 0))
    key_fk("chest", f, None, (4 - 3 * kick, 0, 0))
    key_fk("gun", f, (0, 0.035 * kick, 0), (-4 * kick, 0, 0))   # back along the barrel, muzzle up
    key_fk("head", f, None, (-5, 0, 0))
for tgt, x, y in ((foot_l_t, 0.12, -0.18), (foot_r_t, -0.12, 0.12)):
    key_obj(tgt, 0, (x, y, 0.10))
actions.append(bake("Shoot", N, True))

# ---- Death: hit, knees buckle, fall onto the back
clear_all()
N = 40
keys = [(0, 0, 0, 0), (6, -10, 0.0, -0.05), (16, -35, -0.25, -0.35), (28, -85, -0.8, -0.85), (40, -88, -0.82, -0.86)]
for f, root_pitch, drop, _ in keys:
    key_fk("root", f, None, (root_pitch, 0, 0))
    key_fk("pelvis", f, (0, drop * 0.2, 0))
    key_fk("chest", f, None, (-min(25, -root_pitch * 0.3), 0, 0))
    key_fk("head", f, None, (-min(30, -root_pitch * 0.4), 0, 8 if f >= 28 else 0))
    key_fk("gun", f, (0, 0, 0), (min(60, -root_pitch), 0, 30 if f >= 16 else 0))
for f, kz in ((0, 0.10), (16, 0.16), (40, 0.12)):
    key_obj(foot_l_t, f, (0.12, -0.15 if f else 0.0, kz))
    key_obj(foot_r_t, f, (-0.12, 0.1 if f else 0.0, kz))
actions.append(bake("Death", N, False))

# ------------------------------------------------------------------------------------------------ export
# drop the helpers and constraints so only the baked keys are exported
for pb in PB:
    for c in list(pb.constraints):
        pb.constraints.remove(c)
for o in list(scene.objects):
    if o.type == "EMPTY":
        bpy.data.objects.remove(o, do_unlink=True)
# keep only the five baked clips (the hand-keyed setup actions would otherwise be exported too)
keep = {a.name for a in actions}
for act in list(bpy.data.actions):
    if act.name not in keep:
        bpy.data.actions.remove(act)
rig.animation_data_create()
rig.animation_data.action = None

bpy.ops.object.select_all(action="DESELECT")
rig.select_set(True)
body.select_set(True)
bpy.context.view_layer.objects.active = rig
scene.frame_start, scene.frame_end = 0, 60
bpy.ops.export_scene.fbx(
    filepath=bpy.path.abspath(OUT_FBX),
    use_selection=True,
    object_types={"ARMATURE", "MESH"},
    apply_scale_options="FBX_SCALE_ALL",
    axis_forward="-Y",   # Blender front (-Y) becomes Unreal's forward (+X)
    axis_up="Z",
    add_leaf_bones=False,
    use_armature_deform_only=False,
    mesh_smooth_type="FACE",
    bake_anim=True,
    bake_anim_use_all_actions=True,
    bake_anim_use_nla_strips=False,
    bake_anim_force_startend_keying=True,
    bake_anim_simplify_factor=0.0,
)
print("exported", OUT_FBX, "with", [a.name for a in actions])

# ------------------------------------------------------------------------------------------------ previews
# set LEGON_PREVIEW=<folder> to render a picture of each animation (for checking the work)
import os
_prev = os.environ.get("LEGON_PREVIEW")
if _prev:
    cam_data = bpy.data.cameras.new("Cam")
    cam = bpy.data.objects.new("Cam", cam_data)
    scene.collection.objects.link(cam)
    cam.location = (-2.6, -3.4, 1.5)
    look = Vector((0, 0, 0.95)) - cam.location
    cam.rotation_euler = look.to_track_quat("-Z", "Y").to_euler()
    cam_data.lens = 40
    scene.camera = cam
    sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", "SUN"))
    sun.data.energy = 3.0
    sun.rotation_euler = (math.radians(50), math.radians(10), math.radians(-30))
    scene.collection.objects.link(sun)
    world = bpy.data.worlds.new("W")
    world.color = (0.55, 0.6, 0.65)
    scene.world = world
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 8
    scene.cycles.device = "CPU"
    scene.render.resolution_x, scene.render.resolution_y = 360, 480
    for a, f in (("Idle", 15), ("Walk", 0), ("Run", 0), ("Shoot", 1), ("Death", 40)):
        rig.animation_data_create()
        rig.animation_data.action = bpy.data.actions[a]
        scene.frame_set(f)
        scene.render.filepath = os.path.join(_prev, a + ".png")
        bpy.ops.render.render(write_still=True)
