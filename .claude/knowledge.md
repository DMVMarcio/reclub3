# Workspace Technical Knowledge Base

Index of the current architecture and the user's explicit standing rules. It is imported into `CLAUDE.md`, so it is loaded in every session: keep it compact. It is not a transcript, backlog, or changelog. Apply the memory policy in [agent-persistence.md](rules/agent-persistence.md) before adding anything.

---

## 1. Project Overview & Architecture

Native Windows and Linux port of **Midnight Club 3: DUB Edition Remix** (original Xbox), made by **static recompilation**: the x86 code of the user's own `default.xbe` becomes C++, which is compiled to x64. There is no emulator. The Xbox kernel, Direct3D 8 and DirectSound are reimplemented by the SDK runtime.

- **Stack**: C++20, clang 20.1.8 (portable, `archives/tools/llvm`), CMake + Ninja from VS 2022 Build Tools, Python 3 and PowerShell 7 for tools.
- **SDK**: `sdk/` is our **patched copy** of XboxXBERecomp 0.1.0 (base commit in `sdk/UPSTREAM_COMMIT`; pristine copy in `archives/XboxXBERecomp`).
- **Binaries**: `MC3.exe` (runtime + our overrides) delay-loads `MC3.dll` (the recompiled game code).
- **Flow**: `config/game.toml` + `assets/default.xbe` → `xbe_recomp` → `generated/game/*.cpp` → `MC3.dll`.
- **Game facts**: title id `0x54540079`, XDK 5849, image base `0x10000`, renders 720x480, one simulation step per frame, 1/30 s on the console, the frame's real length here (`src/game/frame_rate.cpp`).
- **Entrypoints**: `sdk/runtime/app/main.cpp` (host), `src/common/game_info.cpp` (what the runtime asks of the game), `src/game/*.cpp` (guest function overrides).
- **PC party & multiplayer**: `src/common/party.cpp` is the room (TCP 31030, protocol `MCP7`: members, votes, start barrier, results); `src/common/party_npcs.cpp` sends cars (UDP 31031; pedestrians are not shared); `src/game/net_*.cpp` join it to the game, one topic each; `src/menu/panel/` is the F10 panel. Overview in [MULTIPLAYER.md](../docs/MULTIPLAYER.md).

---

## 2. Technical Sectors & Agents

| Sector | Agent (`.claude/agents/`) | Skills (`.claude/skills/`) | Scope |
| :--- | :--- | :--- | :--- |
| Orchestration, build, docs, Git | Main session (`CLAUDE.md`) | `project-audit`, `agent-management`, `git-workflow`, `port-testing` | Whole repository |
| Guest code analysis | `reverse-engineer` | `guest-overrides` | `assets/default.xbe`, `generated/game/`, `tools/xdis.py`, `config/game.toml` (reads only) |
| Game behavior & features | `game-architect` | `guest-overrides`, `canonical-design`, `code-structure` | `src/game/`, `src/menu/`, `src/launcher/`, `src/input/`, `src/common/`, `config/game.toml` |
| Runtime: D3D8, GPU, audio, kernel, input | `runtime-architect` | `sdk-runtime`, `canonical-design`, `code-structure` | `sdk/runtime/`, `sdk/tools/` |

---

## 3. Subsystem Deep Dives

- [Project Structure, File Anatomy & Growth Rules](knowledge/project-structure.md) — **read before creating, moving, or splitting files.**
- [Build Pipeline](knowledge/build-pipeline.md) — targets, generated code, stale DLL trap, player-side builds.
- [Linux Version](knowledge/linux-port.md) — the layer under it, how executable and game code meet, building and testing in WSL.
- [Game Internals](knowledge/game-internals.md) — guest addresses: timing, rendering, movies, sound, overrides in place.
- [Runtime & Local SDK Patches](knowledge/runtime-patches.md) — how the runtime works, what we changed and why, how to update the SDK.
- [Game Archives & Mods](knowledge/archives-and-mods.md) — "Dave" format, asset layout, loose-file mods.
- [Reference Ports](knowledge/reference-ports.md) — where RDR and BLACK already solved items of our roadmap.
- [Release & Deploy Workflow](knowledge/release-workflow.md) — version bump locations, `release.bat` packaging, zip safety audit, tagging, GitHub Releases, and continuous release notes.
- [Subsystem Documentation Template](knowledge/templates/subsystem-deep-dive-template.md)
- User-facing docs: [STATUS](../docs/STATUS.md) (verified / unverified / limitations), [ROADMAP](../docs/ROADMAP.md) (the 8 improvements), [RELEASE_NOTES](../docs/RELEASE_NOTES.md) (living `[Unreleased]` changelog).

---

## 4. Explicit Standing User Rules

Record **ONLY** instructions explicitly intended to govern future work. Do not infer rules from individual requests.

- `[Priority]` Performance and fidelity to the original game come first. The 8 improvements of `docs/ROADMAP.md` come after, but every design decision must keep them possible.
- `[Vision]` The port aims at the best experience in graphics, performance and usability, better than the original game, without losing its original look.
- `[Configurable]` Every improvement and every correction that changes what the player sees or feels has a setting of its own, so that a modest computer, or a player who wants the game as it was, can choose one by one.
- `[Distribution]` Nothing of the game is ever distributed: no ISO, no original code (recompiled included), no assets. The player supplies their own ISO in `assets/`, as in the other ports.
- `[Antivirus]` As far as possible, nothing that an antivirus may take for malware: no injection into other processes, no code patched into memory at run time, no packed or obfuscated executables, no system-wide input hooks. Changes to the game are compiled in.
- `[Autonomy]` Free to test, create, download, and run anything needed, and to use `archives/` for tools. When something cannot be done, stop and ask the user.
- `[SDK]` XboxXBERecomp is the main tool of the port; the ports in `archives/recomps/` serve as examples.
- `[Memory]` Keep knowledge limited to explicit standing rules and verified architecture.
- `[Git]` Commit mode: `auto`. After the required validation, commit each task without asking, as atomic English Conventional Commits, and report the hash. Push only when authorized.
- `[Release Notes]` Continuously update `docs/RELEASE_NOTES.md` under `## [Unreleased]` after every player-facing change (feature, fix, or behavior change) in concise English grouped under `Added` / `Changed` / `Fixed` / `Notes`, so notes accumulate across chats and AI agents until release. Follow `.claude/knowledge/release-workflow.md` when cutting or publishing a new version.
- `[Comments]` Comment mode: `free`. Explain the why: guest addresses, console behavior, and constraints are not self-evident.
- `[Format]` clang-format on `src/` only, never on `sdk/`: `./dev.ps1 -Exec "clang-format -i src/input/keyboard.cpp"`; check with `./dev.ps1 -Exec "clang-format --dry-run -Werror src/input/keyboard.cpp"`. Format only the files changed in the task.
- `[Canonical Code]` Reuse the runtime's helpers and our tools before writing new ones (see the `canonical-design` skill).
- `[Structure]` Place and compose files as recorded in `project-structure.md`; keep `sdk/` diffs minimal.
- `[Tests Out of Sight]` Test runs never open on the user's screen, change the monitor's resolution or come to the front: `tools/run.ps1` keeps them on a desktop of their own.
- `[Validation Scope]` Match checks to the actual impact, per the central matrix, and stop when they pass.

---

## 5. Build, Test & Run Commands

Run from the repository root in PowerShell.

| Command | Purpose |
| :--- | :--- |
| `./dev.ps1` | Configure and build all into `out/build/release` (about 20 s incremental, 265 s from scratch) |
| `./dev.ps1 -Target MC3` | Build one target (`MC3`, `MC3_code`, `xbe_recomp`, `xbe_symbols`) |
| `./dev.ps1 -Exec "<cmd>"` | Run a command inside the toolchain environment |
| `./tools/run.ps1 -Shots 10,30 [-Capture 20]` | Run the port out of sight, take pictures, show the log, close it (`-Visible` shows it on the screen) |
| `./tools/scenarios.ps1 -Inputs @{name="12:start ..."} -Shots 42,50` | Several scripted runs at once in `out/test/<name>` |
| `. ./tools/paths.ps1` | Names for the scripted ways into the game (`$career`, `$arcade`, `$rain`, `$race`, `$tokyo`), in the city after about 15 s |
| `./tools/renderers.ps1 -Shots 60,64` | The same scripted input on D3D12, D3D11 and Vulkan |
| `./tools/shader_pack.ps1` | Compiled shaders of our own passes for the package, `shaders.bin` (seven minutes) |
| `wsl -d reclub3 -- bash tools/linux/build.sh ReClub3 ReClub3_code` | Build the Linux version; `run.sh`, `package.sh` and `toolchain.sh` beside it ([details](knowledge/linux-port.md)) |
| `python tools/sheet.py out.png <name>...` | Contact sheet of the pictures in `out/shots/<name>` |
| `python tools/xdis.py dis\|calls\|refs\|str <arg>` | Disassemble and search `default.xbe` |
| `python tools/mem.py last <addr>[:count]` | Read guest memory from the last F3 capture |
| `python tools/translation.py sheet\|pack\|check` | Edit and check the Portuguese (`src/common/portuguese.inc`) as a table |
| `python tools/dave.py list\|extract <archive> ...` | List or extract the game's archives |
| `python tools/pictures.py list\|sheet ...` | The menus' pictures, with the key the runtime gives each |
| `python tools/example_mod.py` | Make the models and sounds of `examples/mods/colossus` (needs numpy) |
| `python tools/pcsx2_names.py <pack>` | Table from PCSX2's texture names to our keys (about 90 s) |

Environment variables: `MC3_INPUT` (scripted input), `MC3_HURRY=0` (no hurry through the menus), `MC3_CITY`, `MC3_SKY`, `MC3_SHOWER`, `MC3_LOOK`, `MC3_LOOK_AT` (what a run sees), `MC3_HURT="<dent> <scratch>"` (a damaged car), `MC3_WEAR="<dirt> <heat>"` (dirty cars with hot brakes), `MC3_GARAGE=1` (from the city straight to the garage), `XBE_PERF=<s>` (frame times), `XBE_VERBOSE=1` (every log line), `MC3_DEBUG=1` (the game's own prints), `MC3_CLOCK=1` (game clock against the real one), `MC3_VOLUME=<percent>` (`tools/run.ps1` sets 5), `MC3_LAUNCHER` (0 leaves the launcher out, clicks script it; `MC3_INPUT` alone skips it), `XBE_SHOTS="17,18"` with `XBE_SHOT_DIR` (the renderer writes its own pictures), `XBE_CAPTURE_DIR`, `XBE_CAPTURE_INPUTS=1` (constants of every draw in a capture), `XBE_D3D12_DEBUG`.

There is no automated unit test suite; behavior is checked with scripted runs (`port-testing` skill).
