"""Legon Ops - brings the realistic effects into /Game/LegonOps/FX.

Run in the Unreal Editor's console box (not while playing):
    py "C:/Users/HP/Documents/Unreal Projects/LegonOps/Tools/Unreal/import_fx.py"

Art/FX/*.png (Tools/Art/fire_sim.c + make_fx_textures.py) and Art/FX/LegonQuad.fbx, plus three materials:
M_LOFlip     translucent: simulated smoke and fire from a flipbook, two frames blended, soft where it meets walls
M_LOFlipAdd  additive: muzzle flames
M_LODecal    deferred decal: bullet holes and scorch marks
"""
import glob
import os
import unreal

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
src = os.path.join(project, "Art", "FX")
PATH = "/Game/LegonOps/FX"
lib = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary

tasks = []
for f in sorted(glob.glob(os.path.join(src, "*.png"))) + [os.path.join(src, "LegonQuad.fbx")]:
    t = unreal.AssetImportTask()
    t.filename, t.destination_path = f, PATH
    t.automated = t.replace_existing = t.save = True
    tasks.append(t)
tools.import_asset_tasks(tasks)
for path in lib.list_assets(PATH):
    a = unreal.load_asset(path)
    if isinstance(a, unreal.Texture2D):
        decal = "Decal" in a.get_name()
        a.set_editor_property("srgb", decal)
        a.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT if decal else unreal.TextureCompressionSettings.TC_BC7)
        a.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        a.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        lib.save_loaded_asset(a)
    if isinstance(a, unreal.StaticMesh):
        sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        n = sub.get_nanite_settings(a)
        n.set_editor_property("enabled", False)
        sub.set_nanite_settings(a, n, apply_changes=True)
        lib.save_loaded_asset(a)

FLIP = """
float2 cell = 1.0 / Grid;
float f = clamp(Frame, 0.0, Grid * Grid - 1.001);
float i0 = floor(f), i1 = i0 + 1.0, k = Grid > 4.0 ? f - i0 : 0.0;
float2 u = clamp(UV, 0.004, 0.996);
float2 a = (float2(fmod(i0, Grid), floor(i0 / Grid)) + u) * cell;
float2 b = (float2(fmod(i1, Grid), floor(i1 / Grid)) + u) * cell;
float2 dx = ddx(UV) * cell, dy = ddy(UV) * cell;
return lerp(Texture2DSampleGrad(Tex, TexSampler, a, dx, dy), Texture2DSampleGrad(Tex, TexSampler, b, dx, dy), k);
"""
SHADE = """
float cover = S.a;
float hot = S.g * saturate(cover * 6.0) * smoothstep(0.05, 0.35, S.g);
float h = hot * hot;
float3 fire = float3(h * 3.0, pow(h, 1.3) * 1.9, pow(h, 2.3) * 1.2) * Fire;
return Smoke * (0.30 + 1.25 * S.r) + fire / max(cover, 0.15);
"""
ADD = """
float h = S.g;
return float3(h * 3.0, pow(h, 1.6) * 2.1, pow(h, 2.6) * 1.5) * Fire * Fade;
"""


def make(name, blend, domain=None):
    full = PATH + "/" + name
    if lib.does_asset_exist(full):
        lib.delete_asset(full)
    m = tools.create_asset(name, PATH, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("blend_mode", blend)
    if domain:
        m.set_editor_property("material_domain", domain)
    else:
        m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        m.set_editor_property("two_sided", True)
    return m, full


def node(m, cls, x, y, **props):
    e = mel.create_material_expression(m, cls, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def custom(m, code, inputs, x, y, kind):
    e = mel.create_material_expression(m, unreal.MaterialExpressionCustom, x, y)
    e.set_editor_property("code", code)
    e.set_editor_property("output_type", kind)
    pins = []
    for n in inputs:
        c = unreal.CustomInput()
        c.set_editor_property("input_name", n)
        pins.append(c)
    e.set_editor_property("inputs", pins)
    for n, src_node in inputs.items():
        if not mel.connect_material_expressions(src_node, "", e, n):
            unreal.log_error("Legon Ops fx: could not connect " + n)
    return e


def flip(m, tex):
    scalar = lambda n, v, y: node(m, unreal.MaterialExpressionScalarParameter, -1200, y, parameter_name=n, default_value=v)
    t = node(m, unreal.MaterialExpressionTextureObjectParameter, -1200, -200, parameter_name="Tex",
             texture=unreal.load_asset(PATH + "/" + tex), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -1200, -350)
    s = custom(m, FLIP, {"Tex": t, "UV": uv, "Frame": scalar("Frame", 0, 0), "Grid": scalar("Grid", 8, 100)}, -800, -200, unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    return s, scalar


P = unreal.MaterialProperty
m, full = make("M_LOFlip", unreal.BlendMode.BLEND_TRANSLUCENT)
s, scalar = flip(m, "T_LOFlipBoom")
smoke = node(m, unreal.MaterialExpressionVectorParameter, -1200, 200, parameter_name="Color", default_value=unreal.LinearColor(0.2, 0.19, 0.17, 1))
rgb = custom(m, SHADE, {"S": s, "Smoke": smoke, "Fire": scalar("Intensity", 6, 400)}, -400, -200, unreal.CustomMaterialOutputType.CMOT_FLOAT3)
mel.connect_material_property(rgb, "", P.MP_EMISSIVE_COLOR)
al = custom(m, "return (1.0 - pow(saturate(1.0 - S.a), 1.8)) * saturate(Fade);", {"S": s, "Fade": scalar("Opacity", 1, 500)}, -400, 100, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
soft = node(m, unreal.MaterialExpressionDepthFade, -150, 100, fade_distance_default=45.0)
mel.connect_material_expressions(al, "", soft, "Opacity")
if not mel.connect_material_expressions(scalar("Soft", 45, 600), "", soft, "FadeDistance"):
    unreal.log_error("Legon Ops fx: could not connect Soft")
mel.connect_material_property(soft, "", P.MP_OPACITY)
mel.recompile_material(m)
lib.save_asset(full)

m, full = make("M_LOFlipAdd", unreal.BlendMode.BLEND_ADDITIVE)
s, scalar = flip(m, "T_LOMuzzleFront")
rgb = custom(m, ADD, {"S": s, "Fire": scalar("Intensity", 6, 400), "Fade": scalar("Opacity", 1, 500)}, -400, -200, unreal.CustomMaterialOutputType.CMOT_FLOAT3)
mel.connect_material_property(rgb, "", P.MP_EMISSIVE_COLOR)
mel.recompile_material(m)
lib.save_asset(full)

m, full = make("M_LODecal", unreal.BlendMode.BLEND_TRANSLUCENT, unreal.MaterialDomain.MD_DEFERRED_DECAL)
t = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -800, 0, parameter_name="Tex", texture=unreal.load_asset(PATH + "/T_LODecalBullet"))
mel.connect_material_property(t, "RGB", P.MP_BASE_COLOR)
mel.connect_material_property(t, "A", P.MP_OPACITY)
mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -400, 300, r=0.95), "", P.MP_ROUGHNESS)
mel.recompile_material(m)
lib.save_asset(full)
unreal.log("Legon Ops fx: done")
