# Roadmap

Performance and fidelity to the original first, improvements after. Every improvement is **off by default or configurable**, so
that the original mode always exists. Techniques other ports already use are listed in
[reference-ports.md](../.claude/knowledge/reference-ports.md).

## 0. Fidelity (in progress)

What is missing is in [STATUS.md](STATUS.md).

## 1. Configurable Keyboard

- Done: keys, mouse buttons and the buttons of a real controller (`src/input/`), changed on the controls screen
  (`src/menu/controls_screen.cpp`) or in `settings.toml`.
- Done: a key turns the wheel little by little (`src/input/key_steering.h`; General > Key Steering, or `gradual_steering`, brings
  back the whole turn at once), and the game's prompts show keys while the keyboard is the device used last
  (`src/game/key_prompts.cpp`).
- Missing: steering with the mouse (left out for now by the user's choice), bindings for each controller of its own.

## 2. Settings Embedded in the Game

- Done: Options > PC Options, in the main menu and in the pause menu (`src/game/options_menu.cpp`), on a Video Options screen that
  the game carried but never offered. Video Settings, Graphics and General have the rows of the F10 panel (`sdk/runtime/app/panel.cpp`) and the
  language (`src/menu/options_rows.cpp`). The panel stays for texture dumping and as a way in when a menu is not at hand. Both change
  the same values.
- Controls opens the port's own screen. In the main menu it is on the building like the game's menus (`src/game/menu_wall.cpp`);
  in the pause menu, which has no wall, it is flat over the picture.
- Every text is in the game's five languages (`src/menu/menu_text.cpp`): a new row needs its words there.

## 3. 60+ FPS

- Done: `src/game/frame_rate.cpp`. The game's step is the real length of each frame, so MAX FRAME RATE (F10, `fps_cap`) sets the
  rate: 30, 60, the monitor's, or more. `console_frame_rate = true` in `settings.toml` brings the console's timing back.
- Interpolation was planned and is not needed: the engine was built for 30 and 60 fps, and the car covers the same distance at 30,
  60, 75 and 120. The few values it counts in frames are scaled by hooks in `config/game.toml`.
- Missing: long races, replays, system link and police at high rates (see [STATUS.md](STATUS.md)).

## 4. Higher Resolutions and Ultrawide

- Done by the SDK: output and render resolution above the original, and the game's native 16:9.
- Done: true ultrawide, up to 32:9 (`src/game/wide_picture.cpp`). The game believes in a wider video mode, so it shows and culls more
  of the city at the sides and moves the race's display there; menus, the map and the garage keep the console's layout in the
  middle, with their bars and backgrounds drawn on to the sides; loading screens and movies stay 16:9. **Ultrawide** in PC Options >
  Video Settings (`ultrawide`) brings 16:9 with bars back, at the next start.
- Done: the blue notice of a race at the edge of the picture (`src/game/hud_notice.cpp`; **Notice at Edge**, `notice_at_edge`).
- Missing: the shape follows the window only at the start of the game; the effect targets keep the console's fixed sizes (for
  example 360x240).

## 5. Custom Textures

- Done by the SDK: dumping and replacement as PNG/DDS (`textures\dumps`, `textures\replacement`). Not tested with this game yet.
- Missing: packs with priorities, reloading while playing, and readable names taken from the game's files.

## 6. Graphics

All configurable in real time, on top of `gpu/render_hooks.h`:

- Done: twelve of the game's own effects have a setting each, in PC Options > Effects, applied at once (`src/game/effects.cpp`).
  They are mapped in [game-internals.md](../.claude/knowledge/game-internals.md), section 7, which is where to improve them.
- Done: draw distance of the city's objects and of the traffic, 100 to 400% of the console's, in PC Options > Graphics
  (`src/game/draw_distance.cpp`). People stay as they were: the game keeps a small number of them within about 80 m, and
  spreading them farther would only empty the pavements.
- Next: per-pixel lighting, shadows, fog, depth of field, screen-space reflections, light trails.
- DLSS and FSR need motion vectors, the same data interpolation uses. Do them after item 3.
- Ray tracing: D3D12 and Vulkan only, with the city's geometry handed to the renderer. The most expensive item of the list.

## 7. Multiplayer

- The game has system link and Xbox Live. The SDK implements the Xbox network (`sdk/runtime/xdk/xnet.cpp`), accepts a direct IP
  (`join_ip`), and runs several copies on one PC with `--instance N`.
- Order: local system link, then direct IP, then a substitute for Live.

## 8. Mods

- The files are in the `assets_x.dat*` archives, "Dave" format (`tools/dave.py`, documented in
  [archives-and-mods.md](../.claude/knowledge/archives-and-mods.md)). A `mods/` folder should enter at the game's own file
  layer: a loose file with the same path wins over the archive. That layer is not mapped yet.
- This is also the base for `.hostfs` mods, which are loose files. Mods made for PS2 or PSP only work when the format is the
  same as on the Xbox; models and textures usually are not.
- Memory: idea for later, untested. The runtime gives the game the console's 64 MB (`kPhysicalSize` in
  `sdk/runtime/kernel/memory.h`); a development console had 128 MB. Twice as much would leave room for heavier models, more
  traffic and people, and more of the city at once. The game asks for a heap of about 47 MB as it starts, so that request must
  grow too. What the port itself adds (resolution, textures, menus) lives outside those 64 MB and needs none of this.
- Cars: tuning files are per vehicle and mostly readable (`tune/vehicle/`), models are `resources/vehicle/*.xbck`.

## Under Study: Brazilian Portuguese

Looked into, not started. It is possible, as a sixth choice of the Language row:

- Texts: about 4,200 different ones (18,000 words) in `fonts/mcstrings.*`, and 680 subtitles (5,200 words) in `tune/subtitle/`,
  by identifier and with one column per language. Ours would be kept in the port by identifier, our own words only, and put in
  as the game looks a text up; that place is not mapped yet.
- Fonts: the race's and the titles' have every Portuguese letter. The menu's (`smallspace`) lacks six: ã, õ, Ã, Õ, Â and Ê.
  They can be composed when the game starts, from the letters and accents of the player's own copy.
- Layouts: `tune/ui/*/es` leaves room for longer words and can serve.
- Stay in English: voices, and words painted in pictures.
