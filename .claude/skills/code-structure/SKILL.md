---
name: code-structure
description: Enforces the project's folder structure, file anatomy (overrides, host features, tools), separation of layers, and folder growth rules. Use before creating, moving, splitting, or substantially growing any file or folder.
---

# Skill: Code Structure, File Anatomy & Growth

## Scope
This skill prevents three recurring failures of AI-written code:
1. **Misplaced files**: a file is put wherever is convenient instead of where the project's structure says it belongs.
2. **Inconsistent anatomy**: a new file is composed differently from its siblings of the same kind (different internal order, naming, exports, colocation).
3. **Unbounded growth**: monolith files and flat folders keep growing because nobody stops to split or group them.

The verified facts for this project live in `.claude/knowledge/project-structure.md` (folder map, anatomy per file kind, naming, layer boundaries, size budgets). This skill defines how to apply and maintain them. Read that file before creating, moving, or splitting files.

---

## 1. Placement Check (Before Creating or Moving a File)
1. Locate the target in the folder map of `.claude/knowledge/project-structure.md`.
2. Open 2–3 existing siblings of the same kind (same folder, same role) and mirror them: file name, comment header, include order, anonymous namespace, and how the feature is connected.
3. Ask: **"Where would the next five files like this one go?"** If the honest answer is "into the same flat folder, next to unrelated files", apply the growth rules (Section 4) before adding the file.
4. If no recorded rule covers the case, follow the closest existing pattern and record the decision in `project-structure.md` (verified structure only, never a task log).

---

## 2. File Anatomy (Internal Composition)
Every file kind has a canonical internal order recorded in `project-structure.md`. Match it when creating a file and when adding code to an existing one. Do not reorder files outside the task's sector; inside it, "Leave the Sector Better" (Section 4) applies.

The kinds of this project are the **guest override** (`src/game/*.cpp`), the **host feature** (`src/{common,input,menu}/<topic>.{h,cpp}`), and the **tool** (`tools/`). Files under `sdk/` follow their upstream neighbors.

---

## 3. Separation of Concerns
### Layers
- **Console behavior** → `sdk/runtime/`. **This game's behavior** → `src/`. **Recompiler corrections** → `config/game.toml`. A fix in the wrong layer works today and breaks at the next SDK update.
- `src/game` may use `src/menu`, `src/input` and `src/common`; never the other way around. `sdk/` never includes from `src/`.

### Thin Edges (Hard Rule)
Entry points only translate and forward:
- **`game_info.cpp`** holds the table and one-line adapters. Feature logic lives in the feature's file.
- **An override or hook** reads its arguments and guest state, calls a named function, writes the result, and returns with the right convention. Anything longer than about 40 lines moves to a function that takes plain values, which can then be tested without the game.
- **Interface code** (panel tab, in-game menu) shows and edits settings; it does not hold the rules that apply them.
- **Tools** parse arguments and call functions, so that other tools can import them.

### Split Triggers (any one is enough)
- The file exceeds its budget in `project-structure.md`, or has more than one reason to change.
- Guest addresses of unrelated game systems share a file.
- A block is duplicated, or would be useful in a second place.

Safety net for kinds without a budget: evaluate past ~500 lines, split past ~1,000. **Excluded**: `sdk/`, `generated/`, `config/game.toml`, and data. Do not introduce a new architectural style without the user's approval.

---

## 4. Folder Growth Rules
Flat folders are fine while small; they must be grouped as they grow. Check these triggers whenever you add a file to a folder:
- **Same-unit siblings**: three or more files share a topic (`interpolation.cpp`, `interpolation_camera.cpp`, `interpolation_objects.cpp`) → give the topic its own folder directly under `src/` (`src/interpolation/`), which the CMake glob already compiles.
- **Folder size**: a folder holds more than ~10–12 files belonging to different units → group them by game system, not by file type.
- **Single consumer**: a helper used by one feature stays in that feature's file; it moves to `src/common/` when a second one needs it.
- **CMake limits**: `src/<folder>/*.cpp` and one folder deeper are globbed, and every folder except `src/game/` counts as shared by all images. Folders inside `src/game/`, or deeper ones, need a `CMakeLists.txt` change in the same commit.

**How to act when a trigger fires:**
- **Small and in scope** (about 5 files or fewer, within the task's sector, imports updated mechanically): do it as part of the task.
- **Larger**: do not silently move dozens of files. Finish the task in the current layout, then explicitly propose the restructure to the user with the target tree.
- **Separate commit**: structural moves go in their own commit (`refactor(structure): ...`), using `git mv` and no content changes besides import paths, so history and review stay clean.
- **Afterwards**: update `project-structure.md`, agent target directories, and any path-based rules.

### Leave the Sector Better (Even When the Task Is About Something Else)
**Does not apply to `sdk/`**: there, the smallest diff wins.

Every task that touches a sector (the feature or folder it changes) also checks that sector against all structure rules, even when the task is a bug fix or a small feature.
- **Check**: the files the task touches and their direct siblings in the same feature or folder: logic inside entry points, duplicated helpers instead of the canonical ones (`.claude/skills/canonical-design/SKILL.md`), misplaced files, wrong file anatomy, size budgets, and folder growth.
- **Small, behavior-preserving fixes** (about 5 files or fewer, all in that sector, no change in behavior or public contracts): apply them in the same task, but commit them separately from the task's own change (`refactor(<scope>): ...`, before or after it), so each diff stays easy to review.
- **Larger fixes**: finish the task first, then propose the restructure to the user with the target tree, and record it under "Known Structure Debt" in `project-structure.md`.
- **Recorded debt**: when the task's sector has entries under "Known Structure Debt", resolve the small ones as above and remove them from the list.
- **Limits**: never mix cleanup into the task's own diff, never change behavior while restructuring, never reach outside the sector, and run the validation the cleanup's impact requires. Mention the cleanup in the task report.

---

## 5. Keeping the Reference Current
When a new kind of file appears or a folder changes, update `project-structure.md` (map, anatomy, budgets) and the paths in agents and rules in the same task. Record debt found outside the task under "Known Structure Debt" and report it; do not fix it silently.
