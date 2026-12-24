---
name: sdk-runtime
description: How to diagnose and patch the console runtime in sdk/runtime (Direct3D 8, GPU backends, DirectSound, kernel, network) without losing the ability to update the SDK. Use for wrong pictures, missing sound, crashes in XDK calls, or any change under sdk/.
---

# Skill: Runtime Diagnosis & SDK Patches

Read `.claude/knowledge/runtime-patches.md` first: draw path, invariants, existing patches.

## 1. Decide Where the Fix Goes
1. Does the console behave this way for **any** game? → `sdk/runtime`.
2. Is it this game's own logic or a wish of ours? → `src/`, through an override or an SDK extension point.
3. Is the function unnamed or misread by the recompiler? → `config/game.toml`.

## 2. Diagnose by Symptom
| Symptom | First steps |
| :--- | :--- |
| Object missing | `XBE_VERBOSE=1`, look for skipped draws and unknown handles; F3 capture and compare the draw lines |
| Wrong color, white or black shapes | F3 capture: find the draw, read blend operation, factors, combiners. Unknown operations print as hexadecimal |
| Wrong speed | `XBE_PERF=5`, then the presentation interval and the fixed step (`game-internals.md`, Section 1) |
| Stops at start | Tail of `out/build/release/logs/mc3.log`, `CrashDumps/`; a symbol set to 0 in the TOML |
| Hang | A spin on hardware (sample counter, vertical blank) or on a library function the host replaced |
| Differs between renderers | `tools/renderers.ps1`; the bug is in one backend. Same everywhere: `d3d8.cpp` or `shaders.cpp` |

Establish the cause before patching: a partial fix that hides the symptom has already misled us once (reference counts without the device fields).

## 3. Console Facts
- Take hardware behavior from evidence: the XDK library code inside `default.xbe`, xemu's source, `nxdk_pgraph_tests`. Cite the source in the comment.
- Use those projects as references for behavior; do not copy GPL code into this repository.

## 4. Patch Rules
- Minimal diff, upstream style, no formatting. Follow `.claude/rules/sdk-patches.md`.
- Add temporary logs with `LOGI`; remove them before finishing.
- Update the patch table and, if the user can notice the change, `docs/STATUS.md`.

## 5. Validate
Build, run the scenario that showed the problem and look at the picture, then `tools/renderers.ps1` for anything under `gpu/` or `xdk/d3d8.cpp`. Compare frame times when the change adds draws or locks.
