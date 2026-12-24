---
name: code-structure
description: Enforces the project's folder structure, file anatomy (the internal order of components, hooks, routes, services, tests), separation of concerns, and folder growth rules. Use before creating, moving, splitting, or substantially growing any file or folder.
---

# Skill: Code Structure, File Anatomy & Growth

<!-- TEMPLATE-NOTICE:START — remove this whole block (START to END) once this file is customized -->
> [!WARNING]
> **GENERIC TEMPLATE — NOT YET CUSTOMIZED FOR THIS PROJECT**
>
> This skill is a generic procedure; the facts about this project belong in `.claude/knowledge/project-structure.md`. You can and MUST edit this skill after studying the project:
> - Replace the default anatomies and size budgets in Sections 2–4 with the ones the project actually uses (or point to `project-structure.md`).
> - Replace the generic examples with real folders and file names from this codebase.
> - Delete defaults for file kinds the project does not have (e.g., no UI, no HTTP routes).
>
> When done, delete this notice block (from `TEMPLATE-NOTICE:START` to `TEMPLATE-NOTICE:END`) and tick this file in the setup checklist of `CLAUDE.md`.
<!-- TEMPLATE-NOTICE:END -->


## Scope
This skill prevents three recurring failures of AI-written code:
1. **Misplaced files**: a file is put wherever is convenient instead of where the project's structure says it belongs.
2. **Inconsistent anatomy**: a new file is composed differently from its siblings of the same kind (different internal order, naming, exports, colocation).
3. **Unbounded growth**: monolith files and flat folders keep growing because nobody stops to split or group them.

The verified facts for this project live in `.claude/knowledge/project-structure.md` (folder map, anatomy per file kind, naming, layer boundaries, size budgets). This skill defines how to apply and maintain them. Read that file before creating, moving, or splitting files.

---

## 1. Placement Check (Before Creating or Moving a File)
1. Locate the target in the folder map of `.claude/knowledge/project-structure.md`.
2. Open 2–3 existing siblings of the same kind (same folder, same role) and mirror them: file name casing, suffixes (`.service.ts`, `use*.ts`, `*.routes.ts`), colocated files (styles, tests, types, stories), and export style.
3. Ask: **"Where would the next five files like this one go?"** If the honest answer is "into the same flat folder, next to unrelated files", apply the growth rules (Section 4) before adding the file.
4. If no recorded rule covers the case, follow the closest existing pattern and record the decision in `project-structure.md` (verified structure only, never a task log).

---

## 2. File Anatomy (Internal Composition)
Every file kind has a canonical internal order recorded in `project-structure.md`. Match it when creating a file and when adding code to an existing one. Do not reorder files outside the task's sector; inside it, "Leave the Sector Better" (Section 4) applies.

Default anatomies, used **only** when the project has no established pattern:
- **UI component / page** (React, Vue, Svelte, …): imports → types/props → the call to its hook/composable/view model → guards/early returns → markup. In Vue SFCs: `<script setup>` (same order) → `<template>` → `<style>`. No business logic in the component (see Section 3, "Logic-Free Views").
- **Hook / composable**: parameters → internal state → derived values → effects/watchers → actions → a return object with a stable shape.
- **Route / controller / handler**: input parsing and validation → authorization → one call to a use case/service → mapping the result to the response → error mapping. No business rules and no direct queries.
- **Use case / service**: injected dependencies → public operations → private helpers. One responsibility per file.
- **Repository / data access**: queries and persistence mapping only; no HTTP, UI, or business decisions.
- **Test**: fixtures and setup → one observable behavior per test (arrange → act → assert).

---

## 3. Separation of Concerns
### Logic-Free Views (Hard Rule)
Components and pages **never** hold business logic or a growing script block. Their logic lives in a separate unit, whatever their size:
- **What may stay in the view**: props, one call to the view's own logic unit (hook, composable, view model), guards/early returns, markup, inline handlers that only forward to an action of that unit (`onClick={() => save(id)}`), and at most one purely visual toggle (open/closed, hover, active tab) with no other logic attached.
- **What must move out**: business rules, data fetching and mutations, validation, state machines, effects/watchers, multi-step handlers, calculations beyond trivial formatting, and anything that could be unit-tested without rendering.
- **Where it goes**, following the project's framework and recorded convention:
  - React / Preact / React Native: a `use*` hook.
  - Vue / Nuxt: a `use*` composable.
  - Svelte / SvelteKit: a `.svelte.ts` module with runes, or a store.
  - Angular: an injectable service or signal store; the component class only binds it to the template.
  - SwiftUI, Jetpack Compose, Flutter, and other class-based UIs: a view model, controller, presenter, or notifier class.
  - Server-rendered templates (Blade, Razor, Jinja, ERB, …): a controller, view model, or presenter; the template only prints prepared data.
- **Pure functions** (formatting, mapping, calculations) go to utils; **network calls** go to the API client/service layer; the hook/composable/class orchestrates them.
- **Beyond UI**: the same rule holds for every entry point. CLI commands parse arguments and call a function, workers and jobs call a service, event handlers call a use case.
- When working on a view or sector that already breaks this rule, fix it under "Leave the Sector Better" (Section 4).

### Thin Edges, Thick Core
- **Routes orchestrate.** Business rules live in use cases/services, persistence in repositories/models, validation in schemas.
- **Split triggers** (any one is enough):
  - The file exceeds its size budget (table below, or the one recorded in `project-structure.md`).
  - The file has more than one reason to change (e.g., layout + data fetching + a business rule).
  - A component or page holds logic that belongs in its logic unit (see "Logic-Free Views"), or a route handler contains a query or a business rule.
  - A block is duplicated, or would be useful in a second place.

### Default Size Budgets
Used **only** until `project-structure.md` records the project's own budgets. Line counts include comments and blank lines.

| Kind | Split the file when |
| :--- | :--- |
| Component / page | > ~250 lines, or any logic that belongs in its hook/composable/view model |
| Hook / composable / view model | > ~200 lines, or 2+ responsibilities |
| Route / controller / handler | > ~150 lines, or contains a query or a business rule |
| Service / use case | > ~400 lines, or 2+ responsibilities |
| Repository / data access | > ~400 lines, or queries for 2+ aggregates |
| Utils / helpers module | > ~300 lines, or groups of unrelated helpers (split by topic: `date.ts`, `currency.ts`) |
| Store / state module | > ~300 lines, or state for 2+ domains |
| Styles (CSS, SCSS, …) | > ~300 lines, or rules for several unrelated components |
| Test file | > ~500 lines, or tests for 2+ units |
| Script / CLI / build tool | > ~300 lines, or 2+ commands or stages |
| Docs, rules, instructions (`.md`) | > ~300 lines, or 2+ independent topics (split into linked files) |
| **Any other file (safety net)** | > ~500 lines: evaluate a split; > ~1,000 lines: split unless it is excluded below |

**Excluded** from budgets: generated files, lockfiles, vendored code, migrations, snapshots, and data/fixture files. Never hand-split these.
- Split along the project's **existing** layers. Do not introduce a new architectural style (e.g., Clean Architecture in a simple MVC project) without the user's approval.

### Page / Screen Decomposition
A page (screen, view, or route component) is a composition shell, not the place where every area's logic lives.
- **Trigger**: split a page once it has 2+ independent visual areas or passes the component budget. Split **by area** (form, filters, results table, details panel), not by code type (no `PageState.ts` / `PageHandlers.ts` dumps).
- **Shell**: the page file only composes the layout, calls the page hook (state shared by several areas: route params, filters, selection, page-level data), and renders the sections.
- **One section per area**: each area becomes a section component with its own hook for that area's state and logic (e.g., `LoginForm` + `useLoginForm`). The page hook must not become a god hook holding every area's logic.
- **State placement**: used by one section → that section's hook; shared by 2+ sections → the page hook; prop drilling deeper than ~3 levels or shared across pages → context/store, following the project's convention.
- **Where page-specific pieces live**: follow the convention recorded in `.claude/knowledge/project-structure.md` (Section 3, "Page-specific components & hooks"). Common conventions:
  - **Mirrored tree**: page `pages/auth/login` → its components in `components/pages/auth/login/`; everything in `components/` outside `pages/` is shared or general-purpose. Page-specific hooks/composables follow the framework's and project's own folder (e.g., `hooks/` in React, `composables/` in Nuxt), mirrored the same way when the project does so (e.g., `composables/pages/auth/login/`). Respect framework auto-import and scan rules: Nuxt, for example, auto-imports only top-level `composables/` files (plus `composables/*/index` files) unless `imports.dirs` is configured, so nested composables need explicit imports or that config.
  - **Colocated**: `pages/auth/login/components/` and `pages/auth/login/hooks/`.
  - If the project has no established convention yet, ask the user the first time a page needs page-specific pieces, then record the answer.
- **Promotion**: when a page-specific component or hook is needed by a second page, move it to the shared folder (in the right domain group) instead of importing it from another page's specific folder.

---

## 4. Folder Growth Rules
Flat folders are fine while small; they must be grouped as they grow. Check these triggers whenever you add a file to a folder:
- **Same-unit siblings**: two or more files share a base name (`youtube.jsx`, `youtube.ts`, `youtube.css`) → move that unit into its own folder (`youtube/`) when adding the next file of it.
- **Folder size**: a folder holds more than ~10–12 files belonging to different units → group them into subfolders by feature/domain (`apps/youtube/`, `apps/chess/`), not by file type.
- **Emerging category**: 3+ files share a domain prefix (`useChatInput`, `useChatScroll`, `useChatHistory`) → group them (`hooks/chat/`) or colocate them with the feature that uses them.
- **Single consumer**: a hook, component, or helper used by only one feature or page belongs to that feature or page (colocated, or in its mirrored page-specific folder, per the project's convention), not in a global shared folder.
- **Consistent units**: once units are grouped (`apps/<app>/`), every unit follows the same internal layout (e.g., `index` entry, view, logic, styles, tests).

*Example*: `apps/youtube.jsx, apps/youtube.ts, apps/youtube.css, apps/twitch.jsx, apps/twitch.ts, apps/notepad.jsx, apps/chess.jsx, …` → `apps/youtube/`, `apps/twitch/`, `apps/notepad/`, `apps/chess/`, each with the same internal layout.

**How to act when a trigger fires:**
- **Small and in scope** (about 5 files or fewer, within the task's sector, imports updated mechanically): do it as part of the task.
- **Larger**: do not silently move dozens of files. Finish the task in the current layout, then explicitly propose the restructure to the user with the target tree.
- **Separate commit**: structural moves go in their own commit (`refactor(structure): ...`), using `git mv` and no content changes besides import paths, so history and review stay clean.
- **Afterwards**: update `project-structure.md`, agent target directories, and any path-based rules.

### Leave the Sector Better (Even When the Task Is About Something Else)
Every task that touches a sector (the feature, page, module, or folder it changes) also checks that sector against all structure rules, even when the task is a bug fix or a small feature.
- **Check**: the files the task touches and their direct siblings in the same feature or folder: poor componentization, logic inside views, duplicated helpers or components instead of the canonical ones (`.claude/skills/canonical-design/SKILL.md`), misplaced files, wrong file anatomy, size budgets, and folder growth.
- **Small, behavior-preserving fixes** (about 5 files or fewer, all in that sector, no change in behavior or public contracts): apply them in the same task, but commit them separately from the task's own change (`refactor(<scope>): ...`, before or after it), so each diff stays easy to review.
- **Larger fixes**: finish the task first, then propose the restructure to the user with the target tree, and record it under "Known Structure Debt" in `project-structure.md`.
- **Recorded debt**: when the task's sector has entries under "Known Structure Debt", resolve the small ones as above and remove them from the list.
- **Limits**: never mix cleanup into the task's own diff, never change behavior while restructuring, never reach outside the sector, and run the validation the cleanup's impact requires. Mention the cleanup in the task report.

---

## 5. Layer Boundaries (Dependency Direction)
Respect the dependency direction recorded in `project-structure.md` (e.g., view → hooks → services → API client; route → use case → repository). Never import "upwards" (a service importing a component) or sideways into another feature's internals; go through the feature's public entry when the project uses one.

---

## 6. Extraction Procedure (Used by `project-audit`)
1. **Folder map**: list top-level and second-level folders. For each, write one line with its purpose, what belongs there, and how it is organized (by feature, by type, or flat).
2. **Anatomy**: for each file kind, sample 3–5 representative, recently maintained files and derive their internal order, naming, exports, and colocated files. When samples disagree, prefer the majority / most recent pattern and note the deviation.
3. **Conventions**: record naming rules, colocation, barrel/index usage, and layer boundaries.
4. **Budgets**: set size budgets from the project's current typical file sizes (not from the outliers), for every file kind the project has, plus the safety net for any other file. Record where view logic lives (hook, composable, service, view model) in Section 3 of `project-structure.md`.
5. **Debt**: list existing growth smells (oversized files, flat folders past the threshold) under "Known Structure Debt" and report them to the user. Do not fix them during the audit.
6. **Path-scoped rules (Claude Code)**: for areas with a strong anatomy (e.g., components, API routes), also write a short rule in `.claude/rules/<area>.md` with a `paths:` frontmatter (e.g., `paths: ["src/components/**/*.tsx"]`). Claude Code loads it automatically whenever matching files are touched, so the anatomy is in context exactly when it matters. Keep `.claude/knowledge/project-structure.md` as the full reference.
