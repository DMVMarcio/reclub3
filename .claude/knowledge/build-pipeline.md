# Subsystem Deep Dive: Build Pipeline

## 1. Scope
From the user's `assets/default.xbe` to a runnable `out/build/release/MC3.exe`.
- `CMakeLists.txt` → `add_xbe_image(MC3 default.xbe game.toml <partitions> game)` from `sdk/cmake/XbeRecomp.cmake`.
- `dev.ps1` finds Visual Studio 2022, its CMake and Ninja, and the portable LLVM, then runs preset `release`. `build.bat` / `release.bat` are the SDK template's scripts for other people's machines.

## 2. Targets
| Target | Produces | Notes |
| :--- | :--- | :--- |
| `xbe_symbols` | `config/game.toml` (first time only) | Finds XDK functions by signature. **The file has hand edits: never regenerate over it.** |
| `xbe_recomp` | `generated/game/` | Runs again when the TOML, an XDK layout, or the xbe changes; rewrites only changed files |
| `MC3` | `MC3.exe` | SDK runtime + `src/*/` + ImGui |
| `MC3_code` | `MC3.dll` | The recompiled code, no C runtime |
| `code_is_current` | — | Touches the DLL after a build (see 3) |

`src/<folder>/*.cpp` is globbed with `CONFIGURE_DEPENDS`: so is one folder deeper: a new file there needs no CMake edit. **`src/game` alone is taken flat**, by the SDK's `add_xbe_image`.

## 3. Constraints & Gotchas
- **Stale DLL trap**: the exe treats a DLL older than itself as outdated and recompiles the game at startup. The `code_is_current` target exists to prevent it. When copying the port, copy exe and DLL together.
- **Restored source trap**: `Copy-Item` keeps the old date, so Ninja does not compile a source file put back from a copy, and the build still holds the version before it. Set its `LastWriteTime` to now.
- `generated/` derives from the game: never edit, never commit. Change behavior with overrides or `[[hook]]`.
- Partition count comes from `partitions` in the TOML.
- `cmake/Upscalers.cmake` downloads FSR 3 and DLSS into `out/build/release/upscalers`, pinned and checked by SHA-256, and copies their DLLs beside the exe. A copy of the port needs those two DLLs as well, or it falls back to FSR 1.
- `cmake/Miniz.cmake` fetches miniz 3.1.0 (reads `.zip` texture packs), pinned by SHA-256 and linked in.
- `cmake/AudioDecoders.cmake` fetches dr_mp3, dr_wav, dr_flac and stb_vorbis (single files at fixed commits, by SHA-256), compiled in `src/common/music/song_file.cpp` alone.
- Third-party code (Zydis, toml++, ImGui 1.91.0, SDL 3.4.16, Vulkan headers, DXC, stb_dxt, bcdec) is fetched by CMake at pinned versions into `out/build/release/_deps`; a from-scratch build needs the network.
- A harmless "`vswhere.exe` is not recognized" line from `vcvars64.bat` may appear before the build output.
- At run time the game files are found in an `assets/` folder beside the exe or up to five folders above, extracted or as an `.iso` (the ISO path is not verified with this game).
- `settings.toml`, `logs/`, `hdd/` (saves), `captures/`, and `CrashDumps/` live beside the exe. `out/build/release/hdd` holds a real save: do not wipe that folder.
