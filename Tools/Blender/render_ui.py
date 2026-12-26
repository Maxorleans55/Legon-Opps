"""Legon Ops - pictures for the interface, taken of the game's own models: the four students' portraits and the weapons.
    python3 render_ui.py -- <guns_folder> <work_folder>      then copy <work_folder>/ui/*.png to Art/UI
"""
import math, os, sys
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, here)
import bpy
from mathutils import Vector
import refine_students as rs
ms = rs.ms
OUT = os.path.join(ms.OUT, "ui"); os.makedirs(OUT, exist_ok=True)
rad = math.radians

def studio(scene, res, samples=64):
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam")); scene.collection.objects.link(cam); scene.camera = cam
    def area(at, to, size, power, col):
        l = bpy.data.lights.new("L", "AREA"); l.size, l.energy, l.color = size, power, col
        o = bpy.data.objects.new("L", l); o.location = at; o.rotation_euler = (Vector(to) - Vector(at)).to_track_quat("-Z", "Y").to_euler(); scene.collection.objects.link(o)
    w = bpy.data.worlds.new("W"); w.use_nodes = True; w.node_tree.nodes["Background"].inputs[0].default_value = (.35, .42, .55, 1); w.node_tree.nodes["Background"].inputs[1].default_value = .5
    scene.world = w
    scene.render.engine, scene.cycles.samples, scene.cycles.device = "CYCLES", samples, "CPU"
    scene.render.film_transparent = True
    scene.render.resolution_x, scene.render.resolution_y = res
    scene.render.image_settings.file_format, scene.render.image_settings.color_mode = "PNG", "RGBA"
    scene.view_settings.view_transform = "Standard"
    return cam, area
def look(cam, eye, to, lens):
    cam.location = eye; cam.rotation_euler = (Vector(to) - Vector(eye)).to_track_quat("-Z", "Y").to_euler(); cam.data.lens = lens

def stage(scene, res=None):
    cam, area = studio(scene, (512, 512))
    area((-1.4, -1.9, 2.3), (0, 0, 1.55), 1.0, 62, (1, .93, .84))        # warm key
    area((1.6, -.9, 1.7), (0, 0, 1.5), 1.4, 16, (.75, .85, 1))           # fill
    area((1.1, 1.5, 2.2), (0, 0, 1.6), .8, 90, (.55, .72, 1))            # cool rim
    area((-1.3, 1.4, 2.0), (0, 0, 1.6), .6, 45, (1, .80, .45))
    return cam
def shot(scene, cam, name, eye, to, lens=50):
    h = bpy.context.object
    n = int(name[1])
    rig = next(o for o in scene.objects if o.type == "ARMATURE")
    p = (rig.matrix_world @ rig.pose.bones["head"].matrix).translation
    f = (rig.pose.bones["head"].matrix.to_3x3() @ rig.data.bones["head"].matrix_local.to_3x3().inverted()) @ Vector((0, -1, 0))
    d = (Vector((f.x, f.y, 0)).normalized() + Vector((-.30, 0, .04))).normalized()
    look(cam, p + Vector((0, 0, .115)) + d * 1.55, p + Vector((0, 0, .085 if n != 4 else .105)), 118 if n != 4 else 104)
    scene.render.filepath = os.path.join(OUT, "T_LOFace%d.png" % n)
    bpy.ops.render.render(write_still=True)

def weapon(src, name, w=1024, h=512):
    scene = ms.reset()
    p = os.path.join(ms.OUT, src)
    for e in ("obj", "mtl"):
        with open("%s.%s" % (p, e), "w") as o: o.write(open(os.path.join(ms.GUNS, "%s_%s.txt" % (src, e))).read())
    bpy.ops.wm.obj_import(filepath=p + ".obj")
    parts = [o for o in scene.objects if o.type == "MESH"]
    for m in bpy.data.materials:
        if m.use_nodes and m.node_tree.nodes.get("Principled BSDF"):
            b = m.node_tree.nodes["Principled BSDF"]; c = b.inputs["Base Color"].default_value
            lift = .010; b.inputs["Base Color"].default_value = (c[0] * 1.5 + lift, c[1] * 1.5 + lift, c[2] * 1.5 + lift * 1.15, 1)
            b.inputs["Roughness"].default_value, b.inputs["Metallic"].default_value = .38, .55
    cam, area = studio(scene, (w, h)); scene.view_settings.exposure = .8
    V = [o.matrix_world @ v.co for o in parts for v in o.data.vertices]
    lo, hi = Vector([min(v[i] for v in V) for i in range(3)]), Vector([max(v[i] for v in V) for i in range(3)])
    c, L = (lo + hi) / 2, (hi - lo).length
    d = Vector((-.20, -1, .22)).normalized()                            # a little from behind and above
    cam.data.type = "ORTHO"; look(cam, c + d * L * 3, c, 50); bpy.context.view_layer.update()
    inv = cam.matrix_world.inverted(); q = [inv @ v for v in V]
    sx, sy = max(v.x for v in q) - min(v.x for v in q), max(v.y for v in q) - min(v.y for v in q)
    cam.data.ortho_scale = max(sx, sy * w / h) * 1.05
    cam.location += cam.matrix_world.to_3x3() @ Vector(((max(v.x for v in q) + min(v.x for v in q)) / 2, (max(v.y for v in q) + min(v.y for v in q)) / 2, 0))
    s = L * L
    area(c + Vector((-.5, -1.2, 1.6)) * L, c, L * 1.4, 42 * s, (1, .95, .88)); area(c + Vector((.9, .4, 1.4)) * L, c, L * .7, 85 * s, (.6, .75, 1)); area(c + Vector((.4, -1.5, -.4)) * L, c, L, 9 * s, (.7, .8, 1))
    scene.render.filepath = os.path.join(OUT, name + ".png"); bpy.ops.render.render(write_still=True)

ms.PREV = OUT
ms.stage, ms.shot, ms.fbx = stage, shot, lambda *a: None
os.environ.pop("LEGON_CLOSE", None); os.environ["LEGON_CLIPS"] = "Pistol:0"      # weapon low, face free
for n in (1, 2, 3, 4):
    ms.build_body = lambda p, n=n: rs.Shim(n)
    g = ms.load_gun; ms.make_student(n)
for a, b in (("AssaultRifle2_1", "T_LOGunRifle"), ("Shotgun_1", "T_LOGunShotgun"), ("Pistol_1", "T_LOGunPistol")): weapon(a, b)
