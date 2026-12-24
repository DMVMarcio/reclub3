---
paths:
  - "sdk/**"
---

# Editing the Patched SDK

- `sdk/` is a third-party copy. Try `app::GameInfo`, `gpu::RenderHooks`, `dsound::SetMixHook`, an override in `src/game/`, or a `[[hook]]` first.
- Patch it only for **console behavior** the runtime lacks or gets wrong. Never put an address or a rule of this game here.
- Keep the diff minimal: no reformatting, renaming, moving, or cleanup of upstream code. clang-format does not run here.
- Add or update the row in Section 3 of `.claude/knowledge/runtime-patches.md` in the same task.
- A new `gpu::State` field must sit in a range the render thread copies; a new shader variant must be in the shader key.
- Renderer changes are checked on D3D12, D3D11 and Vulkan (`tools/renderers.ps1`).
- Full procedure: `.claude/skills/sdk-runtime/SKILL.md`.
