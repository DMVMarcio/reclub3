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

## 3. Interpolated FPS (60+)

- The game has a fixed step: `0x534770` = 1 turns the mode on, `0x4B2D58` = 1/30 is the step, `0x20B6F0` updates the frame clock
  and `0x2D27C0` asks for the interval of two vertical blanks.
- Changing the step to 1/60 is **not** enough: physics, AI and replays may depend on it.
- Plan: keep the simulation at 30 and draw frames in between, interpolating the matrices of the camera, cars and objects between
  two steps. `app::Pace(blanks)` already separates the game's pace from the frame rate cap, and `gpu::RenderHooks` gives access
  to the draws. Alternative to evaluate: a variable step, as other ports did.
- Measured headroom: about 4.5 ms of work per 33.3 ms frame in a race.
- Care: camera cuts, HUD, particles and the game's own motion blur must not be interpolated blindly.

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
