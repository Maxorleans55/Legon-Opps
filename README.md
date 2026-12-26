# Legon Ops (Unreal Engine 5.9)

A first-person shooter fought across the real University of Ghana (Legon) campus. Written in C++ for Unreal Engine 5.9. (An earlier Unity version is at
[Maxorleans55/ug-legon](https://github.com/Maxorleans55/ug-legon).)

**Looking for collaborators.** Programmers, 3D artists, sound designers, map researchers and play-testers are welcome:
start with [CONTRIBUTING.md](CONTRIBUTING.md), which lists work that is ready to pick up.

![The rifle on campus](Docs/rifle.jpg)

| Main menu | Down the sights |
|---|---|
| ![Main menu](Docs/menu.jpg) | ![Red dot sight](Docs/sights.jpg) |

## Open it

1. Install **Unreal Engine 5.9** (Epic Games Launcher) and **Visual Studio 2026** (or 2022 v17.14+) with the
   *Game development with C++* workload.
2. Right-click `LegonOps.uproject` → **Generate Visual Studio project files**.
3. Double-click `LegonOps.uproject`. Unreal asks to build the `LegonOps` module: choose **Yes** (the first build
   takes a few minutes).
4. Press **Play**. The game starts on its own: there is no level to open, everything is built by code.

In the editor, Esc ends Play, so pause with **P**. `BuildLegonOps.bat` does a full rebuild from the command line (close the editor first).

## What is in it

- **The real campus** from `Content/LegonOps/legon-campus.json` (OpenStreetMap buildings, roads, sports fields,
  parks and mapped trees, on real terrain), in the Legon style: white walls, rows of louvred windows on every storey,
  orange-red clay hipped roofs. Nothing is invented on campus.
- **8 missions** at real places, with waves of soldiers and hold-the-zone objectives.
- **Weapons as data**: M-16 rifle, pump shotgun, sidearm; aim down sights, recoil, spread, reloads, grenades.
- **Aiming**: raw mouse (Unreal's smoothing and field-of-view scaling are off in `Config/DefaultInput.ini`), shots taken from the current frame's camera, a short click buffer, recoil you can pull against, and aim assist (friction, tracking, snap when the sights come up, bullet magnetism; Controls > Aim settings).
- **Motion**: damped springs (`LOMotion.h`) for landing dips, lean, recoil, flinches and gun sway; smooth-noise camera shake; hips that turn separately from the chest; footsteps, camera bob and legs on one clock.
- **Effects**: smoke and fire simulated in `Tools/Art/fire_sim.c`, played as flipbooks; bullet holes and scorch marks. Import with `Tools/Unreal/import_fx.py`.
  Gun models: the CC0 Ultimate Gun Pack by Quaternius (`Content/LegonOps/Guns`), loaded at runtime.
- **Soldiers** with head, body and leg hitboxes, steering around buildings, burst fire, a reaction delay,
  deliberate first misses and attack tokens (only a few may shoot at once).
- Sprint, crouch, slide, kill streak UAV, ammo and medkit drops, kill feed, damage arrow, radar, full campus map (M).
- **Graphics presets** (Low to Epic) in the menu, picked automatically on first run, and a frame counter.
  The project is set up for built-in graphics such as Intel Iris Xe (no Lumen or virtual shadow maps yet).

## Code

| File | What it does |
|---|---|
| `LOGameMode` | the game: loading, menus, missions, waves, zones, scoring, drops, results; also the player controller |
| `LOCampus` | builds the campus from the JSON (terrain, areas, buildings with windows and roofs, roads, trees, labels) |
| `LOPlayer` | first-person movement, weapons, aiming, recoil, grenades, health, view model |
| `LOSoldier` | enemy soldiers: state machine, steering, hitboxes, burst fire, attack tokens |
| `LOHUD` | menus (clickable), crosshair, ammo, health, kill feed, radar, campus map, frame counter |
| `LOGunModel` | reads the OBJ/MTL gun models into procedural meshes |
| `LOFx`, `LOSound` | tracers, sparks, explosions, grenades; sound effects synthesised in code |
| `LOCommon` | coordinates, colour materials, basic shapes and the mesh builder |

## Credits

- Map data © OpenStreetMap contributors, ODbL. Terrain: AWS Terrain Tiles.
- Gun models: Ultimate Gun Pack by Quaternius, CC0.

An independent student project, not affiliated with the University of Ghana.

## Students, look and interface

- **Playable students**: four adult students built in Blender (`Tools/Blender/make_student.py`), in navy, gold and white. No University of Ghana crest or logo is used: they are the university's trademarks.
- **Interface**: lobby, loadout strip, level and XP, compass, radar, streaks (UAV with 4, air strike with 5), medals, grenade arc.
- **Surfaces and icons**: `Tools/Art/make_textures.py`; imported with `Tools/Unreal/import_look.py`.
- **Font**: Barlow Condensed, SIL Open Font License 1.1 (`Content/LegonOps/Fonts/OFL.txt`).

Ideas for the interface and lighting came from these videos:
- The Power of Video Game HUDs, Game Maker's Toolkit: https://www.youtube.com/watch?v=4Bv45aPMGyI
- So You Wanna Make Games?? Episode 9, User Interface Design, Riot Games: https://www.youtube.com/watch?v=sc3h5JXtIzw
- Every UI/UX Concept Explained in Under 10 Minutes, Kole Jain: https://www.youtube.com/watch?v=EcbgbKtOELY
- Reward Screen UI in Figma, Deliryun UI Design: https://www.youtube.com/watch?v=zdnOSGj1HHs
- 10 ways to add depth to your web design, Flux Academy: https://www.youtube.com/watch?v=DnieQ3PTRac
- world's shortest UI/UX design course, Juxtopposed: https://www.youtube.com/watch?v=wIuVvCuiJhU
- How To Improve Performance in Unreal Engine 5, Pitchfork Academy: https://www.youtube.com/watch?v=S-vO9YNI7zs

## The people

The four students and the enemy are built by `Tools/Blender/refine_students.py` from the MakeHuman body, skins, eyes,
hair and clothes (CC0) that come with MPFB2 (github.com/makehumancommunity/mpfb2), in the game-ready form packed by
HumanForge (github.com/abdulrehman043/humanforge). Their gear, braids and colours are our own. Bring them into the
project with `Tools/Unreal/import_people.py`.
## The gun in your hands

`Tools/Blender/make_viewmodel.py` builds what first person shows: each student's own forearms and hands closed round each
weapon (every finger bends until it touches), and the weapons (Quaternius, CC0) with bevelled, worn edges, a red dot
sight and loose parts: magazine, pump, slide. `Tools/Unreal/import_viewmodel.py` brings them in. The movements
(reloading, pumping, kick, running, changing weapons) are in `ALOPlayer::PoseHands` and `ApplyView`.
