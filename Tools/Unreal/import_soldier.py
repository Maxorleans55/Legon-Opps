"""Legon Ops - imports Art/LegonSoldier.fbx (made by Tools/Blender/make_soldier.py) into /Game/LegonOps/Soldier.

Run in the Unreal Editor's console:  py "Tools/Unreal/import_soldier.py"
(the path is relative to the project folder). It imports the skeletal mesh, its skeleton, materials and the
Idle, Walk, Run, Shoot and Death animations, and saves them.
"""
import os
import unreal

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
fbx = os.path.join(project, "Art", "LegonSoldier.fbx")
dest = "/Game/LegonOps/Soldier"

# start from an empty folder so old or renamed clips do not linger
if unreal.EditorAssetLibrary.does_directory_exist(dest):
    unreal.EditorAssetLibrary.delete_directory(dest)

task = unreal.AssetImportTask()
task.filename = fbx
task.destination_path = dest
task.automated = True
task.replace_existing = True
task.save = True
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

for path in task.imported_object_paths:
    unreal.log("Legon Ops imported: " + path)
assets = unreal.EditorAssetLibrary.list_assets(dest, recursive=True)
unreal.log("Legon Ops soldier folder now has %d assets: %s" % (len(assets), ", ".join(a.split("/")[-1] for a in assets)))
