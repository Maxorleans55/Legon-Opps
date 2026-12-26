"""Legon Ops - while playing: prints where every hostile is, twice a second for 20 seconds."""
import unreal
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
state = {"n": 0, "t": 0.0}
def tick(dt):
    state["t"] += dt
    if state["t"] < state["n"] * 2.0:
        return
    state["n"] += 1
    try:
        p = unreal.GameplayStatics.get_player_pawn(w, 0).get_actor_location()
        out = []
        for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.LOSoldier):
            q = a.get_actor_location()
            out.append("%s (%.0f,%.0f,%.0f) %.0fm" % (a.get_name()[-2:], q.x / 100, q.y / 100, q.z / 100, (q - p).length() / 100))
        unreal.log("probe ai t%.0f player (%.0f,%.0f,%.0f) | %s" % (state["t"], p.x / 100, p.y / 100, p.z / 100, " | ".join(out)))
    except Exception as e:
        unreal.log("probe ai stopped: %s" % e); state["n"] = 99
    if state["n"] >= 10:
        unreal.unregister_slate_post_tick_callback(handle)
handle = unreal.register_slate_post_tick_callback(tick)
