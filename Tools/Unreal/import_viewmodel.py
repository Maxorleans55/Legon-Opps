"""Legon Ops - brings the first-person arms and weapons (Tools/Blender/make_viewmodel.py) into /Game/LegonOps/View.

Run in the Unreal Editor's console box (not while playing):
    py "C:/Users/HP/Documents/Unreal Projects/LegonOps/Tools/Unreal/import_viewmodel.py"

The skin and shirts are the students' own materials (/Game/LegonOps/People); the weapons get M_LOGun: worn metal.
"""
import glob
import os
import zipfile
import unreal

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
art = os.path.join(project, "Art", "View")
V, P = "/Game/LegonOps/View", "/Game/LegonOps/People"
lib, mel = unreal.EditorAssetLibrary, unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
with zipfile.ZipFile(os.path.join(project, "Art", "View.zip")) as z:
    for n in z.namelist():
        if n == os.path.basename(n) and n.endswith((".fbx", ".png")):
            z.extract(n, art)
if lib.does_directory_exist(V):
    lib.delete_directory(V)
tasks = []
for f in sorted(glob.glob(os.path.join(art, "*.fbx")) + glob.glob(os.path.join(art, "*.png"))):
    t = unreal.AssetImportTask()
    t.filename, t.destination_path = f, V
    t.automated = t.replace_existing = t.save = True
    tasks.append(t)
tools.import_asset_tasks(tasks)

wear = unreal.load_asset(V + "/T_LOWear")
wear.set_editor_property("srgb", False)
wear.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
lib.save_loaded_asset(wear)

m = tools.create_asset("M_LOGun", V, unreal.Material, unreal.MaterialFactoryNew())
node = lambda cls, x, y: mel.create_material_expression(m, cls, x, y)
def scalar(name, v, x, y):
    e = node(unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name); e.set_editor_property("default_value", v)
    return e
def math(cls, a, ap, b, bp, x, y):
    e = node(cls, x, y)
    mel.connect_material_expressions(a, ap, e, "A"); mel.connect_material_expressions(b, bp, e, "B")
    return e
pic = node(unreal.MaterialExpressionTextureSampleParameter2D, -1000, 0)
pic.set_editor_property("parameter_name", "Wear"); pic.set_editor_property("texture", wear)
pic.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
col = node(unreal.MaterialExpressionVectorParameter, -1000, -260)
col.set_editor_property("parameter_name", "Color"); col.set_editor_property("default_value", unreal.LinearColor(.06, .063, .07, 1))
Mul, Add = unreal.MaterialExpressionMultiply, unreal.MaterialExpressionAdd
two = scalar("ToneAmount", 1.0, -800, 200); off = scalar("ToneBase", 0.5, -800, 280)
tone = math(Add, math(Mul, pic, "G", two, "", -620, 60), "", off, "", -460, 60)
mel.connect_material_property(math(Mul, col, "RGB", tone, "", -280, -120), "", unreal.MaterialProperty.MP_BASE_COLOR)
r = math(Add, math(Mul, pic, "R", scalar("RoughAmount", 0.35, -800, 400), "", -620, 360), "", scalar("RoughBase", 0.28, -800, 480), "", -460, 360)
mel.connect_material_property(r, "", unreal.MaterialProperty.MP_ROUGHNESS)
mel.connect_material_property(scalar("Metallic", 0.5, -280, 520), "", unreal.MaterialProperty.MP_METALLIC)
mel.recompile_material(m)
lib.save_loaded_asset(m)

# colour, roughness, metal
LOOK = {"Receiver": ((.085, .089, .097), .46, .5), "Polymer": ((.050, .051, .055), .60, 0), "Lower": ((.110, .114, .122), .42, .6), "Steel": ((.19, .195, .205), .36, .85),
        "Barrel": ((.080, .081, .085), .38, .8), "Grip": ((.075, .042, .024), .60, 0), "Edge": ((.42, .43, .45), .32, .9), "Knob": ((.55, .34, .04), .5, .3), "Base": ((.030, .030, .033), .6, 0)}
made = {}
def gun_material(kind):
    if kind not in made:
        mi = tools.create_asset("MI_LOGun_" + kind, V, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        c, rough, metal = LOOK[kind]
        mel.set_material_instance_parent(mi, m)
        mel.set_material_instance_vector_parameter_value(mi, "Color", unreal.LinearColor(c[0], c[1], c[2], 1))
        mel.set_material_instance_scalar_parameter_value(mi, "RoughBase", rough - .175)
        mel.set_material_instance_scalar_parameter_value(mi, "Metallic", metal)
        mel.update_material_instance(mi); lib.save_loaded_asset(mi)
        made[kind] = mi
    return made[kind]

n = 0
for path in lib.list_assets(V):
    a = unreal.load_asset(path)
    if not isinstance(a, unreal.StaticMesh):
        continue
    ns = a.get_editor_property("nanite_settings")         # needs a newer graphics mode than this PC uses, and drops small edges
    ns.set_editor_property("enabled", False)
    a.set_editor_property("nanite_settings", ns)
    slots = []
    for i, s in enumerate(a.get_editor_property("static_materials")):
        slot = str(s.get_editor_property("material_slot_name"))
        if slot.startswith("V"):
            mat = unreal.load_asset("%s/MI_S%s_%s" % (P, slot[1], slot.split("_")[1]))
        else:
            mat = gun_material(slot.split("_")[-1])
        a.set_material(i, mat); slots.append(slot + "=" + (mat.get_name() if mat else "?"))
    lib.save_loaded_asset(a); n += 1
    if "Gun" in path or "1_Rifle" in path:
        b = a.get_bounds()
        unreal.log("Legon Ops view: %s %s size %s" % (a.get_name(), slots, b.box_extent))
for path in lib.list_assets(V):                       # what the importer made for the slots
    a = unreal.load_asset(path)
    name = a.get_name()
    if isinstance(a, (unreal.Material, unreal.MaterialInstanceConstant)) and name != "M_LOGun" and not name.startswith("MI_LOGun"):
        lib.delete_asset(path)
unreal.log("Legon Ops view: done, %d meshes" % n)
