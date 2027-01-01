# Project Structure, File Anatomy & Growth Rules

Verified reference for **where files live and how they are composed**. Read it before creating, moving, or splitting files; apply it with `.claude/skills/code-structure/SKILL.md`. It is not a task log.

---

## 1. Folder Map & Logic
| Path | What belongs here | Organization |
| :--- | :--- | :--- |
| `src/common/` | Host code shared by every image of the game: game info, language, the Portuguese texts and letters, archive reader, loader of libraries, the full screen, what the computer is busy with, settings that several folders read, the add-ons' folders and packs, the names of PCSX2's textures, later mods | One topic per file; `music/` holds the player's songs: library, tags, readers, reading ahead, the game's words for them; `ps2/` makes files of the PS2 version the Xbox's, one file per kind of thing |
| `src/input/` | What the player presses: controls, bindings of the keyboard and the controller, rebinding, the setup of unknown controllers (`pad_setup`, `pad_mapping`), what is on their buttons (`pad_signs`), the mouse as a pointer (`pointer`) and as what turns the camera (`look`), scripted input. Knows nothing of the game or of menus | One topic per file, flat |
| `src/menu/` | The port's own menus: rows, texts, fonts, screens and the overlay drawn with ImGui. No guest addresses; `src/game` puts them into the game | One screen or drawing topic per file. `ui` draws, `option_list` has every option, `option_help` explains it and `option_view` shows a page of them, for the launcher too; `panel/` is the F10 panel; letters in `fonts/`, embedded |
| `src/launcher/` | The window before the game: its own window, drawing (`canvas.h`) and pages, the profiles, the add-ons, the download of DLSS. Rows come from `src/menu/option_list`, texts from `words.inc` and `src/menu/option_help.inc` in six languages; it draws with `src/menu/ui`. No guest state: nothing of the game is loaded yet | One page or service per file; `addons/` holds the Add-ons tab, a section for each kind (`page.cpp`), and what installs them |
| `src/game/` | Overrides of guest functions and hook targets, compiled only into this image | One game topic per file (`files.cpp`, `debug.cpp`), flat |
| `src/modding/` | Mods with scripts: Lua and what it may call (`api*`, `prelude.inc` is the part in Lua), glTF models, the objects, lights and sounds of mods, what of them is solid, their text on the screen. Knows nothing of the game: `world.h` is what it asks of it, and `src/game/mod_world.cpp` answers | One topic per file, flat |
| `src/upscale/` | FSR 1, FSR 3 and DLSS behind one frame description (`temporal.h`). Knows nothing of the game; `src/game/scene_pass.cpp` feeds it | One library per file, with what belongs to one renderer or system apart (`fsr3_sides.h`, `ngx_vulkan.cpp`, `windows/`, `linux/`); `fsr3/` is the glue of AMD's source, built once for each renderer |
| `src/raytracing/` | Ray tracing: `card.h` is what it asks of a graphics card, with Direct3D 12 and Vulkan behind it; the shader compiler, the world rays walk through, the passes that follow them. Knows nothing of the game; `src/game/ray_scene.cpp` feeds it | One part per file, flat |
| `src/<folder>/windows/`, `src/<folder>/linux/` | What only one of the systems has, behind a header in the folder above: the launcher's drawing, files, downloads and updates, what the computer is busy with, letters for drawings. The other system does not compile it | The same file names on both sides |
| `third_party/` | Source of others that has to be changed or has no release to download: `fidelityfx/`, AMD's FSR 3, its upscaler and frame generation. Changes are told in `THIRD_PARTY.md` | Upstream layout, never reformatted |
| `cmake/` | CMake code of the port itself: third-party downloads | One topic per file |
| `config/game.toml` | XDK symbols, ABI maps, instruction hooks. Generated once, then **hand-edited** | Hand edits carry a `# by hand:` comment |
| `sdk/` | Patched copy of XboxXBERecomp | Upstream layout, never reorganized |
| `tools/` | Python analysis tools and PowerShell test scripts; `linux/` builds, runs and packages the Linux version | One tool per file |
| `examples/` | What creators start from: `mods/colossus`, all made by `tools/example_mod.py`, nothing of the game or of others | One folder per example |
| `docs/` | User-facing documents: `STATUS.md`, `ROADMAP.md`, `MODDING.md` (the guide for creators) | Flat |
| `.claude/` | AI rules, knowledge, skills, agents | See `.claude/knowledge.md` |
| `generated/` | Recompiled game code. **Never edit** | Ignored by Git |
| `assets/` | The user's extracted game. **Never modify** | Ignored by Git |
| `archives/` | The user's ISO, pristine SDK, reference ports; `archives/tools/` holds downloaded toolchains | Ignored by Git; only `archives/tools/` is ours to write |
| `out/` | `build/release` (canonical build), `test/<name>` (copies for parallel runs), `shots/` | Ignored by Git |

CMake globs `src/*/*.cpp` and `src/*/*/*.cpp`, leaving out the other system's folders, but `src/game/*.cpp` alone (`add_xbe_image` in the SDK): a folder inside `src/game` needs a CMake change.

---

## 2. File Anatomy by Kind

### Guest override — `src/game/*.cpp`
1. Comment naming the topic
2. Standard includes, then `#include "xdk/hle.h"`, `using namespace kernel;`
3. Anonymous namespace: guest addresses as named `constexpr uint32_t kName`, helpers
4. Per override: comment with the meaning and calling convention, `X86_EXTERN_FUNC(__imp__sub_…)` when the original is called, `X86_FUNC(sub_…)`

Reference: `src/game/debug.cpp`, `src/game/files.cpp`.

### Host feature — `src/{common,input,menu}/<topic>.{h,cpp}`
Header: `#pragma once`, short comment, a namespace named after the topic, few functions. Source: own header, Windows, standard, third-party and SDK includes in blocks; anonymous namespace with tables and state; public functions last. It is connected to the runtime only in `game_info.cpp`.

Reference: `src/input/keyboard.{h,cpp}`.

### Tool — `tools/*.py`, `tools/*.ps1`
Usage in the header comment or docstring, parameters, functions, then the command dispatch. Paths are derived from the script's own location. Python tools read the game's files and never write into `assets/`.

---

## 3. Naming
- Files `snake_case`, functions `PascalCase`, constants `kPascalCase`, globals `g_snake_case`, locals `snake_case` (the SDK's style).
- Overrides keep the recompiler's name `sub_XXXXXXXX` (eight uppercase hex digits).
- Environment variables: `MC3_` for the game, `XBE_` for the runtime.

---

## 4. Layer Boundaries
- `src/game` → `src/menu` → `src/input` → `src/common` → `sdk/runtime`, and `src/launcher` above `src/menu`; only `game_info.cpp`, which connects everything, looks up. Above `sdk/`, a difference between Windows and Linux stands in a `windows/` and `linux/` pair, not in `#ifdef`, unless it is a line or two. The SDK never includes from `src/`; it reaches the game only through `app::GameInfo`, `RenderHooks`, and named hooks.
- A behavior of the **console** belongs in `sdk/runtime`; a behavior of **this game** belongs in `src/`. A game address never appears in `sdk/`.
- `generated/` is consumed only through `X86_FUNC` / `__imp__` and `image_symbols.h`.

---

## 5. Size Budgets & Growth Thresholds
| Kind | Split when | Group when |
| :--- | :--- | :--- |
| Override file (`src/game`) | > 300 lines, or 2+ game topics | > 12 files: propose subfolders together with the CMake glob change |
| Host feature (`src/common`, `src/input`, `src/menu`, `src/launcher`) | > 400 lines, or 2+ responsibilities | 3+ files on one topic |
| Tool script | > 150 lines, or 2+ unrelated commands | > 12 files |
| Docs, knowledge, skills | > 300 lines, or 2+ independent topics | — |

Excluded: `sdk/` (upstream's layout wins, whatever the size), `generated/`, `config/game.toml`.

---

## 6. Known Structure Debt
- `src/modding/model.cpp` (561 lines): posing (bones and animations) could leave the reading of files. `src/game/mod_objects.cpp` (474) and `mod_world.cpp` (352) are past the budget too; `prelude.inc` (656) could be one file per topic.
- `src/game/people_falls.cpp` (395 lines) and `src/game/ragdoll.cpp` (424) are past the budget of a file: getting up could leave the first, the shape of the car the second.
- `src/game/net_career.cpp` (711 lines): the steps of the career (`TakeSteps`, `CatchUp`, `Prize`) could leave as `net_steps.cpp`. `src/game/garage_stance.cpp` (544) is past its budget too.
- `src/game/net_menu.cpp` (795 lines) holds three topics: the way through the network screens, the choice of car, and the race's settings for the room (`CopyNetworkRaceConfig`, `LoadRace`), which could leave as `net_race.cpp`.
- `src/game` has 139 units, past its budget of 12. Proposed, with the CMake glob: `src/game/picture/` (`picture_hooks`, `wide_picture`, `fill_window`, `hud_notice`, `effects`, `scene`, `car_shadow`, `ambient_occlusion`, `wet_road`, `distance_fog`, `light_beams`, `clouds`, `sun_moon`, `city_shape`, `city_shade`, `city_mirror`, `sky_light`, `sun_casters`, `sun_rays`, `street_air`, `steam`, `low_land`, `low_mist`, `far_lamps`, `night_sky`, `grass`, `grass_land`, `litter`, `litter_pass`, `trees`, `foliage`, `plants`, `tree_shape`, `crowns`, `people`, `people_falls`, `ragdoll`, `pavements`, `lightning`, `live_signs`, `bounced_light`, `air`, `weather`, `rain`, `puffs`, `tyre_smoke`, `motion_blur`, `depth_blur`, `lens_drops`, `paint_map`, `view`, `city_lights`, `materials`, `car_paint`, `window_rooms`, `worn_road`, `car_wear`, `hot_air`, `tyre_marks`, `picture_look`, `light_sources`, `event_lights`, `race_cars`, `city_parts`, `scene_pass`, `motion`, `draw_distance`, `movie_lock`, `frame_rate`, `replay`), `src/game/display/` (`race_display`, `gauges`, `display_shader`, `city_map`, `guest_texture`), `src/game/rays/` (`ray_mesh`, `ray_scene`, `ray_shadows`, `ray_occlusion`, `ray_reflections`, `ray_bounce`, `ray_beams`), `src/game/menus/` (`options_menu`, `controls_menu`, `menu_wall`, `menu_mouse`), `src/game/pictures/` (`made_pictures`, `redrawing`, `font_pages`, `letter_boxes`, `button_pictures`, `menu_pictures`) and `src/game/prompts/` (`key_prompts`, `key_textures`, `translation`, `text_entry`).
- `config/game.toml` mixes generated symbols with hand edits; a regeneration would lose them. Proposed: a check script that lists the `# by hand` lines and hooks.
