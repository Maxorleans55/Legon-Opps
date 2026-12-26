"""Legon Ops - while playing: prints what shots and movement hit around the player."""
import unreal
S = unreal.SystemLibrary
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
p = unreal.GameplayStatics.get_player_pawn(w, 0)
eye = p.get_actor_location() + unreal.Vector(0, 0, 40)
unreal.log("probe eye %s" % eye)
N = unreal.DrawDebugTrace.NONE
def show(tag, h):
    if h is None:
        unreal.log("probe %s: nothing" % tag); return
    t = h.to_tuple()
    unreal.log("probe %s: %s" % (tag, [str(x)[:60] for x in t[:12]]))
vis = unreal.TraceTypeQuery.TRACE_TYPE_QUERY1
cam = unreal.TraceTypeQuery.TRACE_TYPE_QUERY2
st = [unreal.ObjectTypeQuery.OBJECT_TYPE_QUERY1]
for name, d in (("down", (0, 0, -1)), ("+x", (1, 0, 0)), ("-x", (-1, 0, 0)), ("+y", (0, 1, 0)), ("-y", (0, -1, 0))):
    b = eye + unreal.Vector(*d) * 6000.0
    show(name + " vis", S.line_trace_single(w, eye, b, vis, False, [p], N, True))
    show(name + " camera", S.line_trace_single(w, eye, b, cam, False, [p], N, True))
    show(name + " static", S.line_trace_single_for_objects(w, eye, b, st, False, [p], N, True))
    show(name + " sphere vis", S.sphere_trace_single(w, eye, b, 5.0, vis, False, [p], N, True))
    show(name + " back vis", S.line_trace_single(w, b, eye, vis, False, [p], N, True))
for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Actor):
    for c in a.get_components_by_class(unreal.ProceduralMeshComponent):
        unreal.log("probe comp %s.%s profile %s enabled %s type %s vis %s cam %s sections %d" % (a.get_name(), c.get_name(), c.get_collision_profile_name(), c.get_collision_enabled(), c.get_collision_object_type(), c.get_collision_response_to_channel(unreal.CollisionChannel.ECC_VISIBILITY), c.get_collision_response_to_channel(unreal.CollisionChannel.ECC_CAMERA), c.get_num_sections()))
