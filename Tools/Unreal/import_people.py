"""Legon Ops - brings the refined students and enemy (Tools/Blender/refine_students.py) into the project.

Run in the Unreal Editor's console box (not while playing):
    py "C:/Users/HP/Documents/Unreal Projects/LegonOps/Tools/Unreal/import_people.py"

Art/Students/LegonStudent1..4.fbx -> /Game/LegonOps/Students/S1..S4
Art/LegonSoldier.fbx              -> /Game/LegonOps/Soldier
Art/Students/Textures/*.png       -> /Game/LegonOps/People, with the materials M_LOPerson and M_LOPersonHair
"""
import glob
import os
import zipfile
import unreal

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
art = os.path.join(project, "Art")
lib = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary
P = "/Game/LegonOps/People"


def bring(files, dest, clean=False):
    if clean and lib.does_directory_exist(dest):
        lib.delete_directory(dest)
    tasks = []
    for f in files:
        t = unreal.AssetImportTask()
        t.filename, t.destination_path = f, dest
        t.automated = t.replace_existing = t.save = True
        tasks.append(t)
    tools.import_asset_tasks(tasks)
    unreal.log("Legon Ops people: %s now has %d assets" % (dest, len(lib.list_assets(dest, recursive=True))))


pack = os.path.join(art, "Students", "Textures.zip")
if os.path.exists(pack):
    with zipfile.ZipFile(pack) as z:
        for n in z.namelist():
            if n == os.path.basename(n) and n.endswith(".png"):
                z.extract(n, os.path.join(art, "Students", "Textures"))
bring(sorted(glob.glob(os.path.join(art, "Students", "Textures", "*.png"))), P)
for path in lib.list_assets(P):
    t = unreal.load_asset(path)
    if isinstance(t, unreal.Texture2D):
        name = t.get_name()
        if name.endswith("ClothN"):
            t.set_editor_property("srgb", False)
            t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            t.set_editor_property("flip_green_channel", True)          # MakeHuman's maps point the other way
        t.set_editor_property("max_texture_size", 2048 if name.endswith("Skin") else 1024)
        lib.save_loaded_asset(t)


def master(name, masked):
    full = P + "/" + name
    if lib.does_asset_exist(full):
        lib.delete_asset(full)
    m = tools.create_asset(name, P, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("used_with_skeletal_mesh", True)
    if masked:
        m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        m.set_editor_property("two_sided", True)
        m.set_editor_property("opacity_mask_clip_value", 0.35)

    def node(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e
    pic = node(unreal.MaterialExpressionTextureSampleParameter2D, -700, 0, parameter_name="Picture", texture=unreal.load_asset(P + "/T_LOS1_Skin"))
    bright = node(unreal.MaterialExpressionScalarParameter, -700, 260, parameter_name="Bright", default_value=1.0)
    mul = node(unreal.MaterialExpressionMultiply, -350, 0)
    mel.connect_material_expressions(pic, "RGB", mul, "A")
    mel.connect_material_expressions(bright, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
    if masked:
        mel.connect_material_property(pic, "A", unreal.MaterialProperty.MP_OPACITY_MASK)
    for pin, prop, v, y in (("Roughness", unreal.MaterialProperty.MP_ROUGHNESS, 0.8, 360), ("Specular", unreal.MaterialProperty.MP_SPECULAR, 0.4, 460)):
        mel.connect_material_property(node(unreal.MaterialExpressionScalarParameter, -350, y, parameter_name=pin, default_value=v), "", prop)
    if name.endswith("Cloth"):
        n = node(unreal.MaterialExpressionTextureSampleParameter2D, -700, 600, parameter_name="Folds", texture=unreal.load_asset(FOLDS),
                 sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_property(n, "RGB", unreal.MaterialProperty.MP_NORMAL)
    mel.recompile_material(m)
    lib.save_asset(full)
    return m


folds = [a.split(".")[0] for a in lib.list_assets(P) if a.split(".")[0].endswith("ClothN")]
FOLDS = folds[0] if folds else ""
plain, hair = master("M_LOPerson", False), master("M_LOPersonHair", True)
cloth = master("M_LOPersonCloth", False) if folds else plain
LOOK = {"Skin": (0.50, 0.40), "Eye": (0.12, 0.5), "Cloth": (0.90, 0.25), "Shoes": (0.65, 0.4), "Hair": (0.80, 0.25), "Brow": (0.85, 0.2), "Lash": (0.85, 0.2)}


def instance(tag, part):
    """tag: S1..S4 or E (the enemy)"""
    name, pic = "MI_%s_%s" % (tag, part), "%s/T_LO%s_%s" % (P, tag, part)
    if not lib.does_asset_exist(pic):
        return None
    full = P + "/" + name
    if lib.does_asset_exist(full):
        lib.delete_asset(full)
    mi = tools.create_asset(name, P, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    has = lib.does_asset_exist(pic + "N")
    mel.set_material_instance_parent(mi, hair if part in ("Hair", "Brow", "Lash") else cloth if has else plain)
    mel.set_material_instance_texture_parameter_value(mi, "Picture", unreal.load_asset(pic))
    if has:
        mel.set_material_instance_texture_parameter_value(mi, "Folds", unreal.load_asset(pic + "N"))
    mel.set_material_instance_scalar_parameter_value(mi, "Roughness", LOOK[part][0])
    mel.set_material_instance_scalar_parameter_value(mi, "Specular", LOOK[part][1])
    mel.update_material_instance(mi)
    lib.save_asset(full)
    return mi


ONLY_MATERIALS = "LEGON_MATERIALS" in globals()      # set by fix_people.py: keep the meshes, renew the materials
sub = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
for tag, fbx, dest in [("S%d" % i, os.path.join(art, "Students", "LegonStudent%d.fbx" % i), "/Game/LegonOps/Students/S%d" % i) for i in range(1, 5)] + [("E", os.path.join(art, "LegonSoldier.fbx"), "/Game/LegonOps/Soldier")]:
    if not ONLY_MATERIALS:
        bring([fbx], dest, True)
    for path in lib.list_assets(dest, recursive=True):
        a = unreal.load_asset(path)
        if not isinstance(a, unreal.SkeletalMesh):
            continue
        mats, done = list(a.get_editor_property("materials")), []
        for k, s in enumerate(mats):
            slot = str(s.get_editor_property("material_slot_name"))
            for part in LOOK:
                if slot == "%s_%s" % (tag, part):
                    mi = instance(tag, part)
                    if mi:
                        s.set_editor_property("material_interface", mi)
                        mats[k] = s                          # the list holds copies
                        done.append(part)
        a.set_editor_property("materials", mats)
        ok = ONLY_MATERIALS or sub.regenerate_lod(a, 4 if tag == "E" else 3)          # simpler copies for people far away
        lib.save_loaded_asset(a)
        for old in lib.list_assets(dest, recursive=True):            # what the importer made for the same parts
            o = unreal.load_asset(old)
            if isinstance(o, unreal.Texture2D) or (isinstance(o, (unreal.Material, unreal.MaterialInstanceConstant)) and o.get_name().split("_")[0] == tag):
                lib.delete_asset(old)
        now = [str(x.get_editor_property("material_interface").get_name()) for x in a.get_editor_property("materials")]
        unreal.log("Legon Ops people: %s uses %s" % (tag, now))
        unreal.log("Legon Ops people: %s %s, slots %s, LODs %s (%d)" % (tag, a.get_name(), done, ok, sub.get_lod_count(a)))
unreal.log("Legon Ops people: done")
