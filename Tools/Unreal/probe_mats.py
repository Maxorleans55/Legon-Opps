"""Legon Ops check: prints which material and picture every person's mesh uses."""
import unreal
L = unreal.MaterialEditingLibrary
for d in ["/Game/LegonOps/Students/S1", "/Game/LegonOps/Soldier"]:
    for a in unreal.EditorAssetLibrary.list_assets(d):
        o = unreal.load_asset(a)
        if isinstance(o, unreal.SkeletalMesh):
            for m in o.get_editor_property("materials"):
                i = m.get_editor_property("material_interface")
                t = None
                if isinstance(i, unreal.MaterialInstanceConstant):
                    t = L.get_material_instance_texture_parameter_value(i, "Picture")
                unreal.log("probe mats %s | %s | %s | %s" % (a.split("/")[-1], m.get_editor_property("material_slot_name"), i.get_path_name() if i else None, "%s %dx%d" % (t.get_path_name(), t.blueprint_get_size_x(), t.blueprint_get_size_y()) if t else None))
