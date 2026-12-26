"""Legon Ops - makes the two effect materials the game's VFX use, in /Game/LegonOps/FX.

Run once in the Unreal Editor's console:
    py "C:/Users/HP/Documents/Unreal Projects/LegonOps/Tools/Unreal/make_fx_materials.py"

M_LOGlow   additive, unlit: Color x Intensity as light (muzzle flashes, tracers, sparks, fireballs)
M_LOSmoke  translucent, unlit: Color with Opacity (smoke, dust)
Both fade towards their silhouette edge (1 - Fresnel), so spheres and boxes read as soft puffs.
Parameters: Color (vector), Intensity (scalar), Opacity (scalar).
"""
import unreal

PATH = "/Game/LegonOps/FX"
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def make(name, blend):
    full = PATH + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(full):
        unreal.EditorAssetLibrary.delete_asset(full)
    m = tools.create_asset(name, PATH, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("blend_mode", blend)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("two_sided", True)

    color = mel.create_material_expression(m, unreal.MaterialExpressionVectorParameter, -900, -100)
    color.set_editor_property("parameter_name", "Color")
    color.set_editor_property("default_value", unreal.LinearColor(1.0, 0.7, 0.3, 1.0))
    inten = mel.create_material_expression(m, unreal.MaterialExpressionScalarParameter, -900, 100)
    inten.set_editor_property("parameter_name", "Intensity")
    inten.set_editor_property("default_value", 1.0)
    opac = mel.create_material_expression(m, unreal.MaterialExpressionScalarParameter, -900, 300)
    opac.set_editor_property("parameter_name", "Opacity")
    opac.set_editor_property("default_value", 1.0)

    # soft edge: 1 - fresnel
    fres = mel.create_material_expression(m, unreal.MaterialExpressionFresnel, -900, 500)
    fres.set_editor_property("exponent", 2.0)
    soft = mel.create_material_expression(m, unreal.MaterialExpressionOneMinus, -650, 500)
    mel.connect_material_expressions(fres, "", soft, "")

    glow = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -650, 0)
    mel.connect_material_expressions(color, "", glow, "A")
    mel.connect_material_expressions(inten, "", glow, "B")

    if blend == unreal.BlendMode.BLEND_ADDITIVE:
        out = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -400, 0)
        mel.connect_material_expressions(glow, "", out, "A")
        mel.connect_material_expressions(soft, "", out, "B")
        both = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -200, 0)
        mel.connect_material_expressions(out, "", both, "A")
        mel.connect_material_expressions(opac, "", both, "B")
        mel.connect_material_property(both, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    else:
        mel.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        alpha = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -400, 300)
        mel.connect_material_expressions(opac, "", alpha, "A")
        mel.connect_material_expressions(soft, "", alpha, "B")
        mel.connect_material_property(alpha, "", unreal.MaterialProperty.MP_OPACITY)

    mel.recompile_material(m)
    unreal.EditorAssetLibrary.save_asset(full)
    unreal.log("Legon Ops made " + full)


make("M_LOGlow", unreal.BlendMode.BLEND_ADDITIVE)
make("M_LOSmoke", unreal.BlendMode.BLEND_TRANSLUCENT)
