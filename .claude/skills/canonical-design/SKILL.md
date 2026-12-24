---
name: canonical-design
description: Enforces reuse of the SDK runtime's helpers and extension points, our tools, and the game's own interface before writing anything new. Use before creating a helper, hook, tool, setting, menu, or overlay.
---

# Skill: Canonical Design & Code Reusability

## Scope
The **"Audit-Before-Creation"** rule for host code, tools, and anything the player sees.

---

## 1. Look Here First

| Need | Canonical place |
| :--- | :--- |
| Read or write guest memory, return from an override | `R32`, `W32`, `G<T>`, `HostPtr`, `Return` (`sdk/runtime/kernel/kernel.h`, `sdk/runtime/xdk/hle.h`) |
| Address of an XDK symbol | `SYM(name)`, `HAS(name)` (`xdk/hle.h`), from `[symbols]` in `config/game.toml` |
| Logging | `LOGE`, `LOGR` (always written), `LOGI` (needs `XBE_VERBOSE` in release) in `core/log.h` |
| Format a guest `printf` call | `FormatGuest` (`kernel/kernel.h`) |
| Settings of the runtime | `app::Get()` / `app::Save()` (`app/app.h`) |
| Settings of the game | `GameInfo::load` / `save`, as `src/common/keyboard.cpp` does |
| Player input | `GameInfo::pad` and `input::Pad`; key names from `src/common/keyboard.cpp` |
| Own rendering pass, target, shader change | `gpu::RenderHooks`, `gpu::PassInfo` (`gpu/render_hooks.h`) |
| Sound mix | `dsound::SetMixHook` (`xdk/dsound.h`) |
| Settings interface | F10 panel: `app::panel::Tab`, `SetColors` (`app/panel.h`) |
| Test runs, pictures, captures, archives | `tools/` (list in `.claude/knowledge.md`, Section 5) |
| A roadmap feature | `.claude/knowledge/reference-ports.md` |

When it exists, use it. When it almost exists, extend it. Only then create it, in the shared place and not inside one feature.

---

## 2. What the Player Sees
- **Blend with the game**: the final settings interface belongs inside the game's own menus, with its `.ui` layouts, fonts, strings, and sounds. The F10 panel is the development and fallback interface.
- **One source of truth**: a setting has one variable and one line in `settings.toml`; the panel, the in-game menu, and shortcuts edit that same value and apply it at once.
- **Defaults are the original**: a new visual or gameplay option starts off, or at the value that reproduces the console.
- **Reachable without a mouse**: every option works with a controller and with the keyboard.
- **Text**: inside the game's menus, cover the game's languages; key names and prompts follow the user's bindings.

---

## 3. Code
- **Single source of truth**: a guest address is defined once. When a second file needs it, move it to a shared header in `src/game/`.
- **Errors**: log with the topic as a prefix (`keyboard: ...`, `game: ...`) and say what was expected. Do not silently ignore a bad setting.
- **Tools**: extend an existing script with a parameter before adding a similar one.
- **Reuse from other projects**: respect the license noted in `reference-ports.md`, keep the attribution, and never paste GPL code.
