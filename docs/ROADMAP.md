# Roadmap

Performance and fidelity to the original first, improvements after. Every improvement is **off by default or configurable**, so
that the original mode always exists. Techniques other ports already use are listed in
[reference-ports.md](../.claude/knowledge/reference-ports.md).

## 0. Fidelity (in progress)

What is missing is in [STATUS.md](STATUS.md).

## 1. Configurable Keyboard

- Done: `src/common/keyboard.cpp`, with keys changed in `settings.toml`.
- Missing: rebinding inside the game, mouse, key icons in place of the Xbox buttons, gradual steering (a key now turns the
  wheel all the way at once).

## 2. Settings Embedded in the Game

- Today: the SDK's ImGui panel (F10, `sdk/runtime/app/panel.cpp`), over the game.
- Plan: an entry of our own in the game's Options menu, with its font and sounds. The layouts are plain-text files
  (`tune/ui/<variant>/<language>/*.ui`) and the texts are in `fonts/mcstrings.*`, all inside `assets_x.dat`; the code that reads
  them is not mapped yet.
- Every setting goes through one place, so the panel and the menu use the same values.

## 3. 60+ FPS

- Done: `src/game/frame_rate.cpp`. The game's step is the real length of each frame, so MAX FRAME RATE (F10, `fps_cap`) sets the
  rate: 30, 60, the monitor's, or more. `console_frame_rate = true` in `settings.toml` brings the console's timing back.
- Interpolation was planned and is not needed: the engine was built for 30 and 60 fps, and the car covers the same distance at 30,
  60, 75 and 120. The few values it counts in frames are scaled by hooks in `config/game.toml`.
- Missing: long races, replays, system link and police at high rates (see [STATUS.md](STATUS.md)).

## 4. Higher Resolutions and Ultrawide

- Done by the SDK: output and render resolution above the original, and the game's native 16:9.
- Missing: true ultrawide (`GameInfo::frame_aspect`), which needs the projection, the culling and the HUD positions adjusted. The
  game already ships separate widescreen layouts (`tune/ui/xboxws`), a good base. Its effect targets have fixed sizes (for
  example 360x240) and must scale along.

## 5. Custom Textures

- Done by the SDK: dumping and replacement as PNG/DDS (`textures\dumps`, `textures\replacement`). Not tested with this game yet.
- Missing: packs with priorities, reloading while playing, and readable names taken from the game's files.

## 6. Graphics

All configurable in real time, on top of `gpu/render_hooks.h`:

- First separate the game's own effects (bloom, motion blur, projected lights, road reflections), to turn each one on or off and
  improve it. A whole frame can already be captured with F3.
- Then: per-pixel lighting, shadows, fog, depth of field, screen-space reflections, light trails.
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
- Cars: tuning files are per vehicle and mostly readable (`tune/vehicle/`), models are `resources/vehicle/*.xbck`.
