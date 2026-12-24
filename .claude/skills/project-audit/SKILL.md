---
name: project-audit
description: Audits new or unfamiliar repositories, bootstraps the knowledge base (.claude/knowledge.md), initializes the default main orchestrator, validates existing agents for drift, and creates specialized sector agents and skills. Use this skill during initial setup or when knowledge.md is missing.
---

# Skill: Initial Discovery, Sectoral Audit & Agent Validation

## Scope
Use this skill when initializing Claude Code in a new project, when `.claude/knowledge.md` is missing or uninitialized, or when an explicit architectural audit is requested. An existing knowledge index with a minor gap needs a targeted update, not a full audit. Do not trigger full repository audits during routine feature, styling, or documentation tasks.

## Knowledge Maintenance Core Principles
The knowledge base (`.claude/knowledge.md`) is an architectural navigation map and an index of explicit standing user rules. It is **NOT** a conversation archive, feature specification, task backlog, or completed-work log. Apply the memory criteria in `.claude/rules/agent-persistence.md` when bootstrapping or maintaining it:

- **Explicit Standing Rules vs. Task Requests**: Persist user rules *only* when explicitly intended to govern future work. For example, "always use kebab-case for component file names" qualifies; adding a button, fixing a bug, or moving a control does not.
- **Concise Index**: Keep the main index short: project overview, ecosystem & stack, entrypoints, subsystem links, explicit standing rules, and essential commands.
- **Dedicated Subsystem Deep Dives**: Move detailed architectural explanations of complex subsystems into `.claude/knowledge/<subsystem>.md` and link them from the index.
- **Hygiene**: Remove obsolete requests, layout minutiae, duplicated rules, approval history, and temporary logs. Retain only reusable technical conclusions.

---

## 1. Discovery Routine (Project Hints)

The knowledge base is already filled in. Use this list to re-verify it after a large change, an SDK update, or a long pause:

1. **Manifests**: `CMakeLists.txt`, `CMakePresets.json`, `sdk/cmake/XbeRecomp.cmake` (pinned third-party versions), `sdk/SDK_VERSION`, `sdk/UPSTREAM_COMMIT`, `dev.ps1`.
2. **Entrypoints**: `sdk/runtime/app/main.cpp`, `src/common/game_info.cpp`, `src/game/*.cpp`, `config/game.toml` (tail: hooks).
3. **Skip when searching**: `generated/` (search it by symbol only), `assets/`, `out/`, `archives/` (except `XboxXBERecomp/` for diffs and `recomps/` for examples), `sdk/xdk/*/signatures.toml`.
4. **Patches**: `diff -rq sdk archives/XboxXBERecomp` must match the table in `.claude/knowledge/runtime-patches.md`.
5. **Overrides**: every `X86_FUNC` in `src/game/` and every `# by hand` line and `[[hook]]` in the TOML must appear in `.claude/knowledge/game-internals.md`.
6. **Status**: `docs/STATUS.md` must not claim more than the runs have shown.

---

## 2. Sectoral Decomposition

Decompose the codebase into clear technical sectors based on domain:

- **Runtime**: Direct3D translation, renderers, shaders, sound, kernel, network (`sdk/runtime/`).
- **Game**: overrides, hooks, features, settings (`src/`, `config/`).
- **Analysis**: understanding the original code and files (`tools/`, `assets/` read-only).
- **Build and test tooling**: `dev.ps1`, CMake, `tools/*.ps1`.

---

## 3. Main Session (Orchestrator) Setup & Synchronization

1. Claude Code has no primary-agent file: the main session is the orchestrator, defined in `CLAUDE.md` at the repository root. Verify it exists and imports `@.claude/knowledge.md`.
2. Synchronize the orchestrator section of `CLAUDE.md` with the discovered entrypoints, active technical sectors, real commands, and the list of dedicated subagents.

---

## 4. Agent Health Check & Drift Validation

Before creating new agents or when re-auditing an evolving codebase:

1. **Path Validity**: Scan `.claude/agents/*.md` and verify that all paths under `Primary Target Directories` actually exist on disk.
2. **Skill Existence**: Verify that skills referenced in prompts point to valid `.claude/skills/<name>/SKILL.md` files.
3. **Permission Scoping**: Restrict shell or file modification permissions for purely analytical or read-only auditing agents.
4. **Concrete vs. Vague Rules**: Eliminate vague generic advice ("write clean code") in favor of concrete directives ("renderer changes are compared on the three backends").
5. **Knowledge Alignment**: Update `.claude/knowledge.md` to reflect active agents and retire any that no longer represent an active domain.

---

## 5. Agent & Skill Generation Protocol

When a domain grows in complexity and justifies a dedicated specialist:

1. **Generate Agent**: Create `.claude/agents/<sector>.md` using the Claude Code subagent schema defined in `.claude/skills/agent-management/SKILL.md`. Name it after the project's own module or directory, and point it at directories that exist.
2. **Settings**: If the agent needs extra shell permissions, propose the lines for `.claude/settings.json` to the user; do not widen permissions on your own.
3. **Generate Dedicated Skill**: Pair the agent with a companion skill under `.claude/skills/<sector>/SKILL.md` detailing domain-specific rules and invariants.
4. **Register in Knowledge**: Add the new domain, agent, and skill to Section 2 of `.claude/knowledge.md`.
5. **Register in Orchestrator**: Update the Domain Specialists list in `CLAUDE.md`.

---

## 6. After an Audit
Fix what drifted, content review only, and commit as `docs(agents): ...` or `chore(agents): ...`. Never invent facts to fill a section: leave a clearly marked TODO. The original generic toolkit is in the Git history (`chore(agents): add the generic Claude Code toolkit`).
