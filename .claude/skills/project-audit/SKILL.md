---
name: project-audit
description: Audits new or unfamiliar repositories, bootstraps the knowledge base (.claude/knowledge.md), initializes the default main orchestrator, validates existing agents for drift, and creates specialized sector agents and skills. Use this skill during initial setup or when knowledge.md is missing.
---

# Skill: Initial Discovery, Sectoral Audit & Agent Validation

<!-- TEMPLATE-NOTICE:START — remove this whole block (START to END) once this file is customized -->
> [!WARNING]
> **GENERIC BY DESIGN — ADD PROJECT-SPECIFIC HINTS AFTER FIRST BOOTSTRAP**
>
> This skill is the setup procedure itself, so most of it stays generic. It is also the skill that adapts every other template file (see Section 6). After the first bootstrap, edit it:
> - Add project-specific discovery hints: monorepo package list, where generated code lives, directories to skip (vendored code, build output), and non-obvious entrypoints.
> - Trim manifest examples for ecosystems the project does not use, if they add noise.
>
> When done, delete this notice block (from `TEMPLATE-NOTICE:START` to `TEMPLATE-NOTICE:END`) and tick this file in the setup checklist of `CLAUDE.md`.
<!-- TEMPLATE-NOTICE:END -->

## Scope
Use this skill when initializing Claude Code in a new project, when `.claude/knowledge.md` is missing or uninitialized, or when an explicit architectural audit is requested. An existing knowledge index with a minor gap needs a targeted update, not a full audit. Do not trigger full repository audits during routine feature, styling, or documentation tasks.

## Knowledge Maintenance Core Principles
The knowledge base (`.claude/knowledge.md`) is an architectural navigation map and an index of explicit standing user rules. It is **NOT** a conversation archive, feature specification, task backlog, or completed-work log. Apply the memory criteria in `.claude/rules/agent-persistence.md` when bootstrapping or maintaining it:

- **Explicit Standing Rules vs. Task Requests**: Persist user rules *only* when explicitly intended to govern future work. For example, "always use kebab-case for component file names" qualifies; adding a button, fixing a bug, or moving a control does not.
- **Concise Index**: Keep the main index short: project overview, ecosystem & stack, entrypoints, subsystem links, explicit standing rules, and essential commands.
- **Dedicated Subsystem Deep Dives**: Move detailed architectural explanations of complex subsystems into `.claude/knowledge/<subsystem>.md` and link them from the index.
- **Hygiene**: Remove obsolete requests, layout minutiae, duplicated rules, approval history, and temporary logs. Retain only reusable technical conclusions.

---

## 1. Discovery Routine (New Repository Bootstrap)

When entering a new or uninitialized workspace, perform this discovery routine:

1. **Manifest & Dependency Inspection**:
   - Inspect package and build manifests to identify the runtime, ecosystem, and pinned tool versions:
     - JavaScript / TypeScript: `package.json`, `pnpm-lock.yaml`, `package-lock.json`, `tsconfig.json`
     - Rust: `Cargo.toml`, `Cargo.lock`
     - Python: `pyproject.toml`, `poetry.lock`, `requirements.txt`, `Pipfile`
     - Go: `go.mod`, `go.sum`
     - C# / .NET: `*.sln`, `*.csproj`, `Directory.Build.props`
     - Java / Kotlin: `pom.xml`, `build.gradle`, `build.gradle.kts`
     - C++: `CMakeLists.txt`, `vcpkg.json`, `conanfile.txt`
2. **Architecture & Pattern Identification**:
   - Determine the primary design pattern: Monorepo, Clean Architecture, Hexagonal, MVC/MVVM, Event-Driven, or Client-Server.
   - Identify core entrypoints (e.g., `src/main.ts`, `cmd/server/main.go`, `src/App.tsx`, `app/main.py`).
3. **Convention Extraction**:
   - File naming conventions (`kebab-case`, `PascalCase`, `camelCase`, `snake_case`).
   - Testing framework and directory structure (`test/`, `tests/`, `__tests__/`, `spec/`).
   - Linters and formatters (`eslint`, `biome`, `prettier`, `clippy`, `ruff`).
4. **Structure & File Anatomy Extraction**:
   - Run the extraction procedure in Section 6 of `.claude/skills/code-structure/SKILL.md`: map folders and the logic behind them, derive the internal order of each file kind from 3–5 real files, and record naming, layer boundaries, size budgets, and existing structure debt in `.claude/knowledge/project-structure.md`.
   - Report existing structure debt (oversized files, overgrown flat folders) to the user; do not fix it during the audit.
5. **Formatter Detection**:
   - Look for formatter configs (`.prettierrc*`, `prettier` key in `package.json`, `biome.json`, `dprint.json`, `.editorconfig`, `[tool.ruff]` / `[tool.black]` in `pyproject.toml`, `rustfmt.toml`, `.clang-format`), `format` / `format:check` / `lint:fix` scripts, pre-commit hooks (`lint-staged`, `husky`, `pre-commit`), and built-in toolchain formatters (`gofmt`, `cargo fmt`, `dotnet format`, `dart format`).
   - Record the exact per-file and check commands in the `[Format]` rule of `.claude/knowledge.md` and in its command table. If none exists, ask setup question 4 from the checklist in `CLAUDE.md`; if the project cannot have a formatter, delete the `[Format]` rule.

---

## 2. Sectoral Decomposition

Decompose the codebase into clear technical sectors based on domain:

- **Web / Frontend**: UI components, design tokens, client state management, routing, frontend API clients.
- **Backend / APIs**: HTTP/gRPC handlers, middleware, services, data models, persistence/ORM, external integrations.
- **Desktop / Mobile**: Native OS bridges, local storage, window/lifecycle management, responsive screens.
- **Data / Pipeline**: Event buses, stream processing, ETL jobs, background workers.
- **DevOps / Tooling**: CI/CD workflows, build scripts, container configs, local dev environment tooling.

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
4. **Concrete vs. Vague Rules**: Eliminate vague generic advice ("write clean code") in favor of concrete architectural directives ("use `zod` schema validation for all API inputs").
5. **Knowledge Alignment**: Update `.claude/knowledge.md` to reflect active agents and retire any that no longer represent an active domain.

---

## 5. Agent & Skill Generation Protocol

When a domain grows in complexity and justifies a dedicated specialist:

1. **Generate Agent**: Create `.claude/agents/<sector>.md` using the Claude Code subagent schema defined in `.claude/skills/agent-management/SKILL.md`. Name it after the project's own module or directory, and point it at directories that exist.
2. **Settings**: If the agent needs extra shell commands, add them to the allow list in `.claude/settings.json`.
3. **Generate Dedicated Skill**: Pair the agent with a companion skill under `.claude/skills/<sector>/SKILL.md` detailing domain-specific rules and invariants.
4. **Register in Knowledge**: Add the new domain, agent, and skill to Section 2 of `.claude/knowledge.md`.
5. **Register in Orchestrator**: Update the Domain Specialists list in `CLAUDE.md`.

---

## 6. Template Customization Pass (First Bootstrap)

Files copied from the starter toolkit carry a `TEMPLATE-NOTICE` block that marks them as generic and explains what to change. During the first bootstrap (and whenever such a block is found):

1. **List them**: search for `TEMPLATE-NOTICE` in `CLAUDE.md` and `.claude/` (e.g., `grep -rl "^<!-- TEMPLATE-NOTICE:START" CLAUDE.md .claude`).
2. **Adapt each file**: read its notice, study the part of the project it concerns, and rewrite the generic content with verified, project-specific facts (real paths, commands, libraries, components).
3. **Fill the structure reference**: complete `.claude/knowledge/project-structure.md` (Section 1, step 4) before adapting agents, so agent target directories match the real folder map.
4. **Create dedicated agents**: for each real technical sector, create an agent (and a companion skill when the sector has its own invariants) following Section 5, named after the project's own modules and targeting directories that exist. Delete or split generic agents that do not fit the project.
5. **Remove the notices**: delete each file's notice only after that file is actually adapted, and tick it in the setup checklist of `CLAUDE.md`. Remove the checklist block itself once nothing else remains.
   - Also update `.claude/settings.json` (allow the real toolchain commands, deny the project's secret files).
6. **Validate & commit**: content/link/frontmatter review only, then commit with `chore(agents): adapt Claude Code toolkit to <project>`.

Never remove a notice from a file that was not adapted, and never invent facts to fill a section: leave a clearly marked TODO instead.
