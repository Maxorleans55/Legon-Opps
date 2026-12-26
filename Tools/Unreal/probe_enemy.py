"""Legon Ops check: while playing, puts the nearest enemy in front of the player (4 m away) to look at it closely."""
import unreal
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
p = unreal.GameplayStatics.get_player_pawn(w, 0)
pc = unreal.GameplayStatics.get_player_controller(w, 0)
s = [a for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Actor) if a.get_class().get_name() == "LOSoldier"]
unreal.log("Legon Ops probe: %d enemies" % len(s))
for i, a in enumerate(s[:3]):
    f, r = pc.get_control_rotation().get_forward_vector(), pc.get_control_rotation().get_right_vector()
    l = p.get_actor_location()
    a.set_actor_location(unreal.Vector(l.x + f.x * (420 + 90 * i) + r.x * (60 + 130 * i), l.y + f.y * (420 + 90 * i) + r.y * (60 + 130 * i), a.get_actor_location().z), False, True)
