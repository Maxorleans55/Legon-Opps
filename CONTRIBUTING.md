# Helping to build Legon Opps

Thank you for looking in. You do not need to be an expert, and you do not need to write C++: models, sounds, facts
about the campus and play-testing help just as much.

## How to join

1. Pick something from the list below, or bring your own idea.
2. Open an issue saying what you would like to do, so two people do not do the same work.
3. Fork the repository, make a branch, and open a pull request into `main`. Small pull requests are easiest to review.

Regular contributors can be given direct access by the owner, [Maxorleans55](https://github.com/Maxorleans55).

## Set up

You need Windows, Unreal Engine 5.9 and Visual Studio with *Game development with C++*. The steps are in the
[README](README.md#open-it). The download is about 150 MB. The game was tuned on a laptop with built-in Intel Iris Xe
graphics, so a gaming PC is not needed.

The people and gun models are made by scripts in `Tools/Blender` (Python with `bpy` and `numpy`). You only need those
if you want to change the models. Importing them into Unreal is done by `Tools/Unreal/import_*.py`.

## Work that is ready to pick up

**Good first tasks**
- Play a mission and report what feels wrong: controls, difficulty, anything you get stuck on.
- Check the campus against the real one: a wrong name, a missing building, a road in the wrong place.
- Test on another PC and report the graphics card, the quality setting and the frame rate (top right in the game).

**Programming (C++)**
- Speed: the game runs at about 17 to 25 frames per second on Intel Iris Xe. Find out what costs the most.
- Enemies: use cover, flank, and call out to each other (`LOSoldier`).
- Settings for remapping keys and for a gamepad (`LOPlayer`, `LOHUD`).
- A packaged Windows build that runs without the editor.

**Art and animation**
- Landmark buildings that look like themselves: Balme Library, the Great Hall, the halls. They are plain blocks now.
- Trees, benches, signs and lamp posts that really stand on campus.
- Smoother walking, running and reloading animations for the students (third person).

**Sound**
- Gunshots, footsteps on grass and tarmac, and campus background sound. Today every sound is synthesised in `LOSound`.

## House rules

- **The campus shows only what is really there.** Do not invent buildings, names or places. Say where a fact comes from.
- **No University of Ghana crest or logo**: they are the university's trademarks. The colours are navy, gold and white.
- **Nothing taken from other games.** Models, sounds and pictures must be your own or free to share (CC0, CC BY and
  similar). Add the source and licence to the README credits in the same pull request.
- Do not commit `Binaries`, `Intermediate`, `Saved` or `DerivedDataCache`; `.gitignore` already leaves them out.
- `.uasset` files cannot be merged. Say in your issue which ones you are changing.
- Build and play one mission before you open a pull request.
- Be kind. Criticise the work, not the person.
