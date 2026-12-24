---
name: guest-overrides
description: How to analyze the recompiled game (default.xbe) and change its behavior with function overrides and instruction hooks. Use before searching for a game address, writing X86_FUNC code in src/game, or editing config/game.toml.
---

# Skill: Guest Analysis & Overrides

## 1. Find the Code
1. Start from something observable: a string (`xdis.py str`), an XDK function (`[symbols]` in `config/game.toml`, then `xdis.py calls <addr>`), or a value in memory (`xdis.py refs <addr>`).
2. Check `.claude/knowledge/game-internals.md` first: it may already be mapped.
3. Disassemble (`xdis.py dis <addr> [bytes]`). Starting in the middle of an instruction gives nonsense lines: move the start until the code reads naturally.
4. `calls` finds direct calls only. For virtual calls, use `refs` on the function's address to find the vtable.
5. The C++ in `generated/game/` shows how the recompiler read the function; search it for `sub_XXXXXXXX`.
6. Confirm meaning at run time: F3 capture (`tools/run.ps1 -Capture <s>`, at least 3 s before the run ends) and `tools/mem.py last <addr>`.

## 2. Override a Function
```cpp
// what it does, stdcall(handle): why we replace it
X86_EXTERN_FUNC(__imp__sub_00123456);
X86_FUNC(sub_00123456) {
    uint32_t handle = R32(ctx.esp + 4);  // the return address is at esp
    __imp__sub_00123456(ctx, base);      // the original
}
```
- Without the original: `Return(ctx, value, stack_args)` sets `eax` and pops the return address plus the callee's stack arguments.
- Guest memory: `R32`, `W32`, `G<T>(va)`, `HostPtr(va)`. Guest pointers are 32-bit values, never host pointers.
- `thiscall`: `this` in `ctx.ecx`, the callee pops. Floats return in `ST(0)` (`X87_ST(0)`), not in `eax`.
- Functions may be shared by unrelated callers (identical code folded, empty functions): check every caller.

## 3. Hook an Instruction
```toml
# why
[[hook]]
at = 0x4085D7
call = "ReadSampleTime"
on_true = 0x4085DC
```
The host function takes `(X86Context& ctx, uint8_t* base)`; with `on_true` / `on_false` it returns `bool` and the code jumps to an instruction of the same function or to `"ret"`. Prefer a function override when one is enough. `[[function]]` and `[[switch]]` correct the recompiler's analysis.

## 4. Name a Missing XDK Function
When the runtime stops on a function it lacks, identify it by its callers and set its address in `[symbols]` with `# by hand: <evidence>`. Example: `BinkWait` and `BinkNextFrame`, found in the movie loop.

## 5. Finish
- `./dev.ps1`; a TOML change recompiles only the generated files that changed.
- Run the scenario that reaches the code (`port-testing` skill).
- Record confirmed addresses in `game-internals.md`, and only confirmed ones.
