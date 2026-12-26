# AdvancedPoseMod

Bone-by-bone posing with inverse kinematics for Cyberpunk 2077 Photo Mode.

V and the characters added in Photo Mode can be posed bone by bone from the **Pose editor** panel and with gizmos on
the joints (rotation, IK for hands and feet, hand presets, eyes, items in hand), and whole poses can be saved, loaded
and shared.

## Download

- [Nexus Mods](https://www.nexusmods.com/cyberpunk2077/mods/35013)
- [GitHub Releases](https://github.com/ObiOneStenobi/CP77AdvancedPoseMod/releases)

Three files with the same features, one per game version:

- `AdvancedPoseMod-<version>-game2.51.zip`: game 2.51
- `AdvancedPoseMod-<version>-game2.5.zip`: game 2.5
- `AdvancedPoseMod-<version>-game2.31.zip`: game 2.31, for setups whose other mods are not updated to 2.5 yet

Install with Vortex, or extract the zip into the game folder (the one containing `bin`). Each file loads only on its
own game version.

## Requirements

- Cyberpunk 2077 2.51, 2.5 or 2.31 (PC), with the matching file
- [RED4ext](https://docs.red4ext.com) for that game version (2.51: 1.32.3 or later; 2.5: 1.31; 2.31: 1.30)
- [redscript](https://github.com/jac3km4/redscript) for that game version (2.51 and 2.5: 0.5.32 or later)
- [Codeware](https://github.com/psiberx/cp2077-codeware) for that game version (2.51: 1.22.5 or later; 2.5: 1.21; 2.31: 1.20)
  (interface translations)

Optional:

- [Breast Jiggle Physics - enabled for TPP, FPP and Photomode](https://www.nexusmods.com/cyberpunk2077/mods/3339) (a separate
  mod, adult page): gives V the breast skeleton in Photo Mode, needed only to pose the breasts of V. Tried on 2.51, 2.5 and 2.31.

Windows only so far: Linux / Steam Deck (Proton) has not been tested.
Any screen shape is supported (16:9, 16:10, ultrawide 21:9 / 32:9): the gizmos follow the game window's size.

To build from source:

- Visual Studio 2022 with the **Desktop development with C++** workload (includes CMake and Git)

## Build

1. Open Visual Studio 2022 → **Open a local folder** → select this folder.
2. Visual Studio detects `CMakePresets.json`. Choose the **Visual Studio 2022 (x64)** configure preset
   and the **Release** build preset.
3. **Build → Build All**. The first configure downloads RED4ext.SDK (needs internet).

Command line alternative (Developer PowerShell for VS 2022):

```powershell
cmake --preset vs2022
cmake --build --preset release
```

The game 2.31 and 2.51 builds use the same sources with their own RED4ext.SDK (`APM_GAME_231`, `APM_GAME_251`):

```powershell
cmake --preset vs2022-231
cmake --build --preset release-231
cmake --preset vs2022-251
cmake --build --preset release-251
```

## Deploy for testing

```powershell
powershell -ExecutionPolicy Bypass -File tools\deploy.ps1
```

This copies `AdvancedPoseMod.dll` (and `config.ini` the first time) into
`<game>\red4ext\plugins\AdvancedPoseMod\`.

## Use

### Pose editor panel

Open Photo Mode and click **Pose editor** (top left).

- Header: **Pose on/off** (custom pose switch), **Gizmos** (joint markers on/off), panel **opacity** (100/75/50/25 %),
**X** hides the panel. These settings are remembered in `panel.ini`.
  Below them icon buttons (rest the mouse on any button for a moment to see a tooltip above it): **Undo**, **Redo**,
  **Mirror**, **Joint limits**, **Auto IK**, the gizmo mode (**Direct** / **Move** / **Rotate** and the axes, see
  Gizmos), and at the far right **Reset** (click twice: the part shown, Body or Face, back to the Photo Mode one).
  **?** opens the info window (marker legend and shortcuts). Under them **Pose / Face** picks what the panel edits,
  each with its own library at the bottom (saved poses, saved expressions). **Pose** has four sections, **Body**,
  **Hair**, **Breasts** and **Clothes**: they share the same saved poses.
- **Reset** (next to the selected part's name) undoes every edit of that part; a pinned hand / foot goes back to where
  the pose puts it (the pin stays). **Right-click a marker** does the same for its part. A small blue dot marks the
  edited parts and the tabs that hold them (a loaded pose or T / A pose alone does not count). Choosing an IK limb also selects that hand / foot above. The IK limb buttons get an orange frame,
  and the hand / foot marker an orange glow, while that limb is pinned. Messages after an action (saved, loaded,
  click again...) appear for a moment above the button that was clicked.
- The panel only shows what applies: the Move rows for parts that can move (hips, held items), the IK rows while the
  chosen limb is pinned. The pose library folds with the arrow on its right (open when the game starts, then remembered until it closes).
- Tabs pick a body region, the buttons below pick the part.
- Drag a value with the mouse, or use **-** / **+**; **0** resets that value.
- **IK**: choose a hand or foot, **Pin** keeps it in place (world or body), the rows move it and turn the elbow/knee.
- **Poses**: unlimited library (`poses\*.json`), five per page (pages under the list), browsed as folders: the
  **Built-in** folder on top holds the **T pose** and **A pose** (lock: they can only be loaded), then the subfolders
  of `poses` (pose packs can ship in their own folder, so they never overwrite each other), then the poses; `..` goes
  back. **Save new** saves the pose in the open folder and lets you type its
  name right away (Enter confirms, Esc keeps the default "Pose 001", ...). Select a pose to **Overwrite**,
  **Load all**, **Load partial**, **Rename** or **Delete** it (overwrite and delete ask for a second click; a pose stays in its folder). While a name
  is being typed, the keyboard only writes the name (Photo Mode keys are ignored); names use letters, digits, spaces,
  `-` and `_`. Saved expressions (`expressions`) are browsed the same way.
- **Load all** takes everything the pose holds; **Load partial** takes only the open section: in Hair, just
  the hair of the pose; in Body, the body with IK and the items in hand, while the hair, breasts and clothes stay as you
  posed them. Saving always keeps all four sections. Hair and clothing edits fit the hairstyle / garment they were made on,
  and a bone pinned to World is pulled to where it was in that pose.
- **Hand poses** (**Hands** tab of the Poses section, in Body): a second library,
  `hands\*.json`, with the palm and fingers of one hand, after the built-in presets (Open, Relaxed, Fist, Point, Grip). Open the tab of a hand (or of its arm), then **Save new**, **Overwrite** or **Load** work on that hand;
  one file poses either hand (the rig is mirrored). Rename, delete, pages and subfolders work as for the poses.
- Every time Photo Mode opens it starts from the game's pose: the edits, held items, Mirror and undo history of the
  previous session are cleared. Save a pose to keep it. While there are edits, leaving Photo Mode asks for
  confirmation (as the game does for its own options). Pose on / off of V is kept from the last session; with Pose on
  the body holds still (Photo Mode poses no longer loop their idle), while the face, hair and Look at camera move.
- **Vehicles**: in Photo Mode inside a vehicle the player on the seat is posed as V (body, hands, face); with Pose on
  the seat animation is frozen. Items put in V's hands there are taken back when leaving Photo Mode.
- **Characters**: when characters are added in the scene (Photo Mode NPC page), a row with the selector `< name >`
  appears under the title (names come from the game's character records): the panel, the gizmos, undo / redo and the
  items in hand work on the character shown there. Every character keeps its own pose; replacing a character in a slot starts it from the game's pose. Saved poses work on
  any of them (V and human characters share the same skeleton). Look at camera works for them as for V (Photo Mode
  NPC page). Only human characters can be posed (animals and objects have other skeletons). The NPC page's facial
  expressions work only on some characters (e.g. Wakako): that is the game, the same happens without this mod.
- A saved pose stores the **whole visible pose** (every body bone, edits and IK included), not just the edits:
  loading it replaces the Photo Mode pose underneath, whatever pose is selected there, and new edits go on top of
  it. The face keeps its Photo Mode expression. **Reset** (Body) goes back to the Photo Mode pose. Poses saved by
  versions before 0.8.1 contain only edits and are still applied on top of the current Photo Mode pose.

### Gizmos

Markers sit on V's joints, linked by lines like a skeleton. Their shape shows what a drag does with the keys held
right now (diamond = rotate, square = move, flat bar = twist; orange = IK), and a label next to the hovered marker says
it too. Finger markers appear when
the camera is close to a hand (or while a hand tab is selected); markers for the outer finger segments appear even
closer.

- Click a marker to select that body part in the panel.
- Markers that cover each other on screen (e.g. the fingers of two hands one over the other): the nearest is drawn on
  top and takes the click. Up close (camera within about a meter of the markers, e.g. while posing the hands) the
  ones behind turn fainter, the more the farther behind (from 1 to 4 cm), and every marker fades with its depth
  behind the nearest one (faintest 40 cm behind); they stay selectable. From farther away (the whole pose) no marker
  fades.
- **Gizmo mode** (tools row: pointer = **Direct**, arrows = **Move**, rings = **Rotate**; **Ctrl+1 / 2 / 3**, axes **Ctrl+4**): Direct drags the markers (as described below); Rotate puts on the selected part
  three rings (red / green / blue = the panel's *forward / back*, *sideways* and *twist*) and an outer white ring
  that turns it as seen from the camera; drag a ring to turn the part around that axis. Move shows arrows that move the hips, held
  items and hands / feet (IK); dragging their center (the selected part's marker) moves it freely, as in Direct. The
  axes button next to them switches between the part's own axes (cube, they turn with it) and the character's (globe). In Rotate / Move the
  other markers only select (click one to put the gizmo on it). A ring stops at the joint limit. The back half of a ring is faint and cannot be picked.
- Drag a white marker to rotate the part: the end of the bone follows the cursor. The head turns as seen from the
  camera instead (left/right around the screen's vertical axis, up/down around its horizontal axis).
- **Ctrl+drag** any marker to twist the part around the bone itself.
- **Alt+drag** any marker to rotate the part freely, like a ball under the cursor: left / right turns it around the
  camera's vertical axis, up / down around its horizontal axis (as the head always does).
- Drag an orange marker (hands and feet) and it follows the cursor on a plane facing the camera (IK, pinned
  automatically). **Shift+drag** it to rotate the hand / foot like any other bone (its tip follows the cursor,
  with a calmer speed); Alt+drag turns it freely. For the hands, *forward / back* bends the wrist towards the palm /
  the back of the hand and *sideways* towards the thumb / the little finger, as for the feet. A pinned
  hand / foot turns only as far as the wrist / ankle can (joint limits). A straight leg / arm bends the natural way
  (knee forward, elbow back).
- The pin row (**Off / World / Body / Hand**, under the limb buttons) sets the pin: *world* keeps the hand / foot where it is whatever the body does;
  *body* makes it follow the shoulder (hips) it hangs from, keeping the arm's (leg's) pose while the torso turns.
  Turning the pin on, or switching between world and body, leaves the hand / foot where it is.
- While a limb is pinned, dragging its upper arm / forearm (thigh / shin) marker turns the elbow (knee) around the
  shoulder -> hand line.
- The orange marker in front of the face is the point both eyes look at: drag it and the eyes converge on it.
- Shift / Ctrl / Alt can be pressed or released during a drag: the action changes on the fly, keeping what was done.
- Close-up gizmos (camera near the hand): palm bones (cup or spread the hand) and thumb base.
- **Hand prop** (green marker, also in the hand tab): the point a held weapon / prop hangs from. Drag to rotate it,
  **Shift+drag** to move it. Dragging the hips moves the whole body (**Shift+drag** rotates them as seen from the camera, like the head); while the hips are selected a grey
  diamond shows V's root (where Photo Mode placed her), with a line to the hips: saved poses keep the hips
  position relative to that point. The eyes turn at most 30 degrees from where the pose points them; with **Eyes (both)** the
  third row is their **focus distance** (nearer = more converged).
- **Auto IK** (magnet icon, on by default): dragging a hand / foot moves it with IK and pins it, Shift+drag rotates
  it. Turned off, dragging rotates the hand / foot like any other bone; Shift+drag moves it with IK only if that
  limb is already pinned in the IK row. Turning a pin off keeps the arm / leg where the IK put it (Reset undoes it).
  With joint limits on, a pinned limb also stops where the hip / shoulder and knee / elbow can no longer follow.
- **Eyes**: the Head tab has one **Eyes** part; its **Both / Left / Right** switch picks one look marker for both eyes
  or one marker per eye.
- The hips marker is violet: it is V's root and moves the whole body.
- **Hand presets** (first entries of the **Hands** list; with a hand tab, or an arm tab, open): Open, Relaxed, Fist, Point, Grip set all the fingers of that
  hand at once (undo and Mirror work as usual); then refine with the finger markers.
- Photo Mode's **Look at camera** (Head / Torso) is driven by the mod, on any pose (Photo Mode, saved, edited): it has
  priority over our eye edits, which wait and come back when it is turned off (head and chest edits stay, the turn
  goes on top). Head: the neck and head turn upright, within the range measured from the chest. Torso: only the back
  turns (and bends up / down), around the character's vertical and side axes as Photo Mode's own; hips and legs keep
  the pose. Turning it on / off and switching Torso / Head is gradual; with the camera behind, head and torso stay on
  their side until the camera is well past. A Photo Mode pose chosen while it is on is taken without the game's own
  turn (it takes a moment while the pose settles).
  Edits of the hips or the back no longer turn the face away (the turn is applied after them), and IK pins are
  measured on the pose without the turn: a world pin stays put, a body pin follows the turned chest.
  The eyes also follow the camera within the game's eye limits, aimed in the face rig. Edited eyes are absolute on the face rig, so expressions that roll
  the eyes (e.g. Whistle) no longer move them. While Look at camera is on, the bones it turns (eyes; head and neck;
  the back and chest with Torso) are grey and cannot be edited. With **Custom** the game turns them towards its own
  point: they keep the game's turn (a loaded full pose leaves them alone too).
- **Eyelids follow the eyes**: when the eyes are turned (eye markers or Look at camera), the eyelids move as the game
  moves them for its own gaze (the upper lid lowers when looking down), by the share the current Photo Mode expression
  allows: expressions that hold the eyelids (squint, wide eyes, wink, closed eyes) keep them almost still. Expressions
  added by other mods follow like the neutral one. Added characters use their own expression (NPC page).
- **Saved poses folder**: the folder icon on the Poses section opens the folder of the saved poses, to share the
  files (in full screen the game is minimized).
- **Face** (Pose / Face selector): the game's own face poses (brows, eyelids, nose, cheeks, lips, jaw, ears, tongue; 13
  rows per page, L+R moves both sides, the left / right rows are bipolar sliders). The rows show the Photo Mode
  expression; moving one sets that pose, and the game's facial solver applies it with its corrective poses and each
  head's own shapes (as CDPR's animations do). The dot marks the zones changed from Photo Mode; a row's reset button
  gives its Photo Mode value back, and choosing another expression in the Photo Mode menu starts from it (Ctrl+Z gives
  the edited face back). Rows stop at 100; the lock in the Face header allows up to 400 (above 100 the extra part
  goes on the bones, past the game's solver, and the face can deform). Values above 100 from expressions of other
  mods stay until the row is moved. Expressions are saved whole in the list below (`expressions\*.json`). Turned eyes go to the game's
  gaze, so the eyelids follow them as in its animations. Faces that ignore the game's solver (e.g. Johnny Silverhand)
  are recognised when a row is moved and posed on the bones. `[Face] GameSolver=0` in config.ini adds the poses to the
  bones instead (no correctives).
- **Reset** (trash icon in the tools row, click twice): resets the part shown, Body (pose, IK, items in hand; the face
  stays) or Face (the Photo Mode expression).
- **Joint limits** (lock icon, on by default): rotations stay within natural ranges (knees and elbows bend one way
  only, the spine, neck, wrists, palm and fingers within human ranges; a hand / foot pinned with IK still bends only as
  far as a wrist / ankle can). Dragging a value stops at the limit. Click the lock to turn them off for full control.
- **In hand**: one row per hand. Click a hand's item to open the item list beside the panel: click the search box
  to type (Enter confirms the text and keeps the list open, Esc stops typing, the eraser clears it), filter with the tabs; recent items
  come first and the star on a row adds it to the **Favorites** tab. **Mods** lists the items added by other mods (puzzle
  piece). An item put there by the Photo Mode pose itself (e.g. the gun of an *Action* pose) shows as
  "(pose)". **X** empties the hand; the **arrow** gives the pose's own item back. Weapons go in either hand; shards and
  braindances are not listed. Move
  or rotate the item with the green hand prop marker. Items (and where they are held) are saved with the pose, the
  Photo Mode pose's own ones too (so the pose loads with them on any Photo Mode pose); **Reset** (Body) gives back the
  pose's own ones. Choosing, emptying or resetting items can be undone.
- **Scene objects** (**Scene** tab of the item list): almost 9,000 objects of the game's scenes, not only items (no characters or
  vehicles), one per hand and character. They follow the hand, are saved with the pose and can be undone. With World Builder
  installed, the objects of its prop packs are listed too.
- **Hair, Breasts, Clothes** (under Pose): the bones the game moves with physics, only the ones the visible hairstyle or
  garment uses. The game gives V no breast skeleton in Photo Mode (many of its other characters have one): on V
  the Breasts section needs a separate mod (see Requirements, optional). Moving a bone bends its chain. **Physics Off** keeps an edited chain still, **Physics On** keeps it moving with the
  edits added. **Pin**: *Body* follows the head / body, *World* keeps the bone where it is in the scene. Mirror and
  undo work here too; the trash icon resets only the section shown.
- **Pin Hand** (IK row, hands only): the hand follows the other hand, or the item it holds.
- While dragging a hand / foot (IK), the eyes' marker or Shift+dragging the hips / a held item, the **mouse wheel**
  moves it nearer or farther (the Photo Mode camera ignores the wheel meanwhile).
- **Undo / Redo** (also **Ctrl+Z** / **Ctrl+Y**): every drag, button or value change is one step (up to 100).
  Every character has its own history: undo works on the character selected in the header, and switching to another
  character and back keeps it.
- **Mirror** (toggle): turning it on changes nothing; from then on, every edit of a left / right part makes the other
  side a mirror copy of that whole limb (arm, hand or leg, IK pin included), following it step by step. Eyes are not
  mirrored.
- **T pose / A pose** (first entries of the pose list): replaces the Photo Mode pose with a neutral one to build a pose from scratch (face and eyes
  keep their edits); **Reset** (Body) goes back.
- Moving a whole finger keeps the extra bend of its segments.

Developers: `cet/` holds a debug window for Cyber Engine Tweaks with raw bone access (not part of the release
package). `config.ini` `[Debug] Log=1` writes detailed diagnostics to the log, `[Probe] TestObjects=1` tries every object of
the item list in Photo Mode, to find those that close the game (`probe\objects_test.txt`; it goes on from there after a
crash), `[Probe] DumpRig=1` writes the skeletons
to `probe\`.

Pose files are written to `<game>\red4ext\plugins\AdvancedPoseMod\poses\<name>.json`.

## Known limitations

- With **Photo Mode UI Improvements**, Judy's body cannot be posed (that mod changes how her body is animated; she is
  also shown offset without this mod). Other characters work with it.
- Rogue (white hair): a piece of her jacket stays still in space. The game does it, also without this mod.

- Characters added in Photo Mode can be posed when they have a human skeleton (V's bones); animals and objects have unrelated
  skeletons and stay unsupported. Their eyelids follow edited eyes like the neutral expression.
- The eyelids follow edited eyes with the share measured for each of the 15 base game expressions; expressions added
  by other mods follow like the neutral one (a closed-eye mod expression may open slightly when the eyes turn).
- Face poses on characters whose face the game's solver does not pose (or with `GameSolver=0`), and poses a
  character's face rig has no track for: added to the bones (male head for male characters), without correctives; the
  rows then start at 0 and the lips together / tighten and jaw close / clench rows do nothing there.
- No automatic feet on the ground: place the feet with IK.
- Each file is built for one game version (2.31, 2.5 or 2.51); on another version the game still starts, but the mod
  stays off (the log says which file to install). `config.ini` `[Compatibility] AllowUnknownGameVersion=1` tries it
  anyway (at your own risk: if the update moved what the mod reads, the game can crash).
- Mods that change Photo Mode's Look at camera (e.g. to hold the look still) are overridden while it is set to
  "camera": `config.ini` `[Compatibility] GameLookAt=1` leaves the head and the back to the game's own turn.
- Some objects (above all from other mods) can close the game when they are created. If the game closes right then, that
  object is left out from the next start: `objects_that_crashed.txt` in the plugin folder lists them (delete a line to
  have that object back).

## Translations

The panel is in English; translations are separate mods that need no change to AdvancedPoseMod. Every text has a
key, and the panel shows the translation that Codeware's localization system has for the game's interface language
(English for the texts a translation leaves out).

To translate:

1. Copy [`tools/translation_template.reds`](tools/translation_template.reds) to
   `r6\scripts\AdvancedPoseMod_<language>\Translation.reds` (e.g. `AdvancedPoseMod_it`).
2. Rename the module and the two classes (`xx` -> your language) and set the language code in `GetPackage`
   (`it-it`, `fr-fr`, `de-de`, `es-es`, `pl-pl`, `pt-br`, `ru-ru`, `zh-cn`, ...).
3. Translate the second text of every line, keeping `{0}` (a name goes there).
4. Reopen Photo Mode to see it; publish the file as a mod that requires AdvancedPoseMod and Codeware.

Texts on fixed-size buttons shrink to fit when they are longer than the English ones. The template lists every key
in use; developers regenerate it with `python tools/gen_loc_template.py` after changing a text.

## Pose file format

```json
{
  "format": "AdvancedPoseMod.Pose",
  "version": 1,
  "name": "my_pose",
  "mode": "additive",
  "skeleton": "V",
  "bones": [
    { "name": "Head", "rotation": [0, 0, 30] },
    { "name": "Hips", "translation": [0, 0, -0.05] }
  ]
}
```

- `rotation`: degrees around the bone's local axes, applied Z * Y * X, on top of the current pose.
- `translation`: meters in the parent bone's space, added to the current pose.
- `ik` (optional): `{ "LeftHand": { "offset": [x, y, z], "swivel": deg }, ... }` for `LeftHand`, `RightHand`,
  `LeftFoot`, `RightFoot`. An enabled chain pins the hand/foot where the original pose put it, plus `offset`
  (meters, character space: X right, Y forward, Z up); `swivel` turns the elbow/knee around the limb axis.

Hand pose files (`hands\*.json`):

```json
{
  "format": "AdvancedPoseMod.Hand",
  "version": 1,
  "bones": { "HandIndex1": [0.0, 0.0, -0.2, 0.98], "InHandThumb": [0.0, 0.1, 0.0, 0.99] }
}
```

- `bones`: palm and finger bones without the `Left` / `Right` prefix, each a local rotation quaternion `[i, j, k, r]`
  from the bone's reference (T pose) rotation. Missing bones are left as they are.

## Layout

```
src/Core      runtime, logging, config, guarded memory reads
src/Game      engine hooks (Photo Mode, animation graph)
src/Math      quaternion helpers
src/Pose      pose targets, override layer, pose files (later: IK)
src/Scripting native functions exposed to redscript / CET (APM_*)
scripts/      redscript: native declarations + pose editor panel and gizmos, interface texts (Localization.reds)
src/Ui        menu state, body part catalog
cet/          developer debug window for Cyber Engine Tweaks
data/         files shipped next to the DLL
docs/         research notes
tools/        developer scripts, translation template (gen_loc_template.py builds it)
```

## Credits

- RED4ext / RED4ext.SDK – WopsS and contributors
- Photo Mode function hashes and structure offsets – psiberx (PhotoModeEx, MIT)
- nlohmann/json – Niels Lohmann (MIT)

## License

MIT – see `LICENSE`. Third-party components keep their own licenses, listed in `THIRD_PARTY_NOTICES.md`.
