---
paths:
  - "src/game/**"
  - "config/game.toml"
---

# Editing Game Overrides and the Recompiler Config

- Confirm address, calling convention, and argument count in the disassembly before overriding (`python tools/xdis.py dis|calls|refs`).
- Respect the convention: `Return(ctx, value, stack_args)` pops what the callee pops (`stdcall`), 0 for `cdecl`.
- Call `__imp__sub_…` to keep the original behavior; replace it entirely only when it touches console hardware or structures.
- Name every guest address as a `constexpr` with a comment on its meaning, and record new ones in `.claude/knowledge/game-internals.md`.
- `config/game.toml` has hand edits: never regenerate it. Mark new ones `# by hand: <reason>`.
- An improvement must be optional, and with it off the original behavior must be intact.
- Full procedure: `.claude/skills/guest-overrides/SKILL.md`.
