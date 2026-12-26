"""Legon Ops - brings the students, first-person arms, interface pictures and surface textures into the project.

Run in the Unreal Editor's console box (not while playing):
    py "C:/Users/HP/Documents/Unreal Projects/LegonOps/Tools/Unreal/import_look.py"

(the students and the enemy have their own script: import_people.py)
Art/Students/LegonArms_*.fbx       -> /Game/LegonOps/Students/Arms
Art/UI/*.png                       -> /Game/LegonOps/UI                (Tools/Art/make_textures.py)
Art/Surfaces/*.png                 -> /Game/LegonOps/Surfaces, plus the material M_LOSurface
"""
import glob
import os
import unreal

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
art = os.path.join(project, "Art")
lib = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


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
    unreal.log("Legon Ops look: %s now has %d assets" % (dest, len(lib.list_assets(dest, recursive=True))))


bring(sorted(glob.glob(os.path.join(art, "Students", "LegonArms_*.fbx"))), "/Game/LegonOps/Students/Arms", True)
bring(sorted(glob.glob(os.path.join(art, "UI", "*.png"))), "/Game/LegonOps/UI")
bring(sorted(glob.glob(os.path.join(art, "Surfaces", "*.png"))), "/Game/LegonOps/Surfaces")

for path in lib.list_assets("/Game/LegonOps/Students/Arms"):     # small meshes: Nanite would only cost time (and needs SM6)
    t = unreal.load_asset(path)
    if isinstance(t, unreal.StaticMesh):
        sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        n = sub.get_nanite_settings(t)
        n.set_editor_property("enabled", False)
        sub.set_nanite_settings(t, n, apply_changes=True)
        lib.save_loaded_asset(t)

for path in lib.list_assets("/Game/LegonOps/UI"):
    t = unreal.load_asset(path)
    if isinstance(t, unreal.Texture2D):
        t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
        t.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        t.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)     # no seam at the end of a fade
        t.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        t.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
        lib.save_loaded_asset(t)
for path in lib.list_assets("/Game/LegonOps/Surfaces"):
    t = unreal.load_asset(path)
    if isinstance(t, unreal.Texture2D):      # grey data, not a picture
        t.set_editor_property("srgb", False)
        t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        lib.save_loaded_asset(t)

# M_LOSurface: Color x detail texture x large soft patches x vertex shade
full = "/Game/LegonOps/Surfaces/M_LOSurface"
if lib.does_asset_exist(full):
    lib.delete_asset(full)
m = tools.create_asset("M_LOSurface", "/Game/LegonOps/Surfaces", unreal.Material, unreal.MaterialFactoryNew())


def node(cls, x, y, **props):
    e = mel.create_material_expression(m, cls, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, out, b, pin):
    if not mel.connect_material_expressions(a, out, b, pin):
        unreal.log_error("Legon Ops look: could not connect %s to %s.%s" % (a.get_name(), b.get_name(), pin))


def times(a, aout, b, bout, x, y):
    n = node(unreal.MaterialExpressionMultiply, x, y)
    link(a, aout, n, "A")
    link(b, bout, n, "B")
    return n


scalar = lambda name, v, x, y: node(unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=v)
masks = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS
color = node(unreal.MaterialExpressionVectorParameter, -1300, -300, parameter_name="Color", default_value=unreal.LinearColor(0.5, 0.5, 0.5, 1))
uv = node(unreal.MaterialExpressionTextureCoordinate, -1900, 0)
detail_uv = times(uv, "", scalar("Tiling", 0.3, -1900, 150), "", -1700, 0)
detail = node(unreal.MaterialExpressionTextureSampleParameter2D, -1500, 0, parameter_name="Detail",
              texture=unreal.load_asset("/Game/LegonOps/Surfaces/T_LOGrass"), sampler_type=masks)
link(detail_uv, "", detail, "UVs")
patch_uv = times(uv, "", scalar("PatchTiling", 0.018, -1900, 450), "", -1700, 350)
patch = node(unreal.MaterialExpressionTextureSample, -1500, 350, texture=unreal.load_asset("/Game/LegonOps/Surfaces/T_LOMacro"), sampler_type=masks)
link(patch_uv, "", patch, "UVs")


def around_one(tex, amount, x, y):
    """1 + (tex - 0.5) x 2 x amount"""
    s = node(unreal.MaterialExpressionSubtract, x, y, const_b=0.5)
    link(tex, "R", s, "A")
    d = node(unreal.MaterialExpressionMultiply, x + 150, y, const_b=2.0)
    link(s, "", d, "A")
    t = times(d, "", amount, "", x + 300, y)
    a = node(unreal.MaterialExpressionAdd, x + 450, y, const_b=1.0)
    link(t, "", a, "A")
    return a


d1 = around_one(detail, scalar("DetailAmount", 1.0, -1300, 150), -1250, 0)
p1 = around_one(patch, scalar("PatchAmount", 0.5, -1300, 500), -1250, 350)
shade = node(unreal.MaterialExpressionVertexColor, -700, 550)
c1 = times(color, "", d1, "", -550, -100)
c2 = times(c1, "", p1, "", -400, 0)
c3 = times(c2, "", shade, "R", -250, 100)
mel.connect_material_property(c3, "", unreal.MaterialProperty.MP_BASE_COLOR)
mel.connect_material_property(scalar("Roughness", 0.9, -400, 300), "", unreal.MaterialProperty.MP_ROUGHNESS)
mel.connect_material_property(scalar("Specular", 0.35, -400, 400), "", unreal.MaterialProperty.MP_SPECULAR)
mel.recompile_material(m)
lib.save_asset(full)
unreal.log("Legon Ops look: done")
