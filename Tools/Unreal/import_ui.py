"""Legon Ops - brings the interface artwork (Art/UI, made by Tools/Art/make_ui_kit.py and Tools/Blender/render_ui.py)
into /Game/LegonOps/UI, uncompressed and with smooth smaller copies, so it stays sharp at every size.

Run in the Unreal Editor's console box (not while playing):
    py "C:/Users/HP/Documents/Unreal Projects/LegonOps/Tools/Unreal/import_ui.py"
"""
import glob
import os
import zipfile
import unreal

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
ui = os.path.join(project, "Art", "UI")
dest = "/Game/LegonOps/UI"
lib = unreal.EditorAssetLibrary
pack = os.path.join(project, "Art", "UI.zip")
if os.path.exists(pack):
    with zipfile.ZipFile(pack) as z:
        for n in z.namelist():
            if n == os.path.basename(n) and n.endswith(".png"):
                z.extract(n, ui)
tasks = []
for f in sorted(glob.glob(os.path.join(ui, "*.png"))):
    t = unreal.AssetImportTask()
    t.filename, t.destination_path = f, dest
    t.automated = t.replace_existing = t.save = True
    tasks.append(t)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
n = 0
for path in lib.list_assets(dest):
    t = unreal.load_asset(path)
    if isinstance(t, unreal.Texture2D):
        t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_BC7 if t.get_name() == "T_LOCampus" else unreal.TextureCompressionSettings.TC_EDITOR_ICON)
        t.set_editor_property("srgb", True)                 # a grey-blue picture can be taken for a normal map
        try:
            t.set_editor_property("normalize_normals", False)
        except Exception:
            pass
        t.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        t.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        t.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        t.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
        t.set_editor_property("filter", unreal.TextureFilter.TF_TRILINEAR)
        t.set_editor_property("never_stream", True)
        lib.save_loaded_asset(t)
        n += 1
unreal.log("Legon Ops ui: %d pictures ready" % n)
