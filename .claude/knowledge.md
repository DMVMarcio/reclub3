# Workspace Technical Knowledge Base

<!-- TEMPLATE-NOTICE:START — remove this whole block (START to END) once this file is customized -->
> [!WARNING]
> **STATUS: NOT YET EDITED — GENERIC TEMPLATE**
>
> This knowledge index has not been filled in for this project yet. Everything below is a placeholder or a generic example (the sector table, target paths, and `pnpm` commands are samples, not facts about this repository). You can and MUST edit this file after studying the project:
> - Section 1: record the real runtime, frameworks, package manager, storage, design pattern, and entrypoints (verified from manifests and source, never guessed).
> - Section 2: list the project's real technical sectors with the dedicated agents and skills that cover them, using directories that actually exist. Remove rows for sectors the project does not have.
> - Section 3: fill in `knowledge/project-structure.md` (folder map, file anatomy, growth thresholds) and link deep dives only for complex subsystems that exist.
> - Section 4: keep the baseline rules, record the answers to the setup questions (commit mode in `[Git]`; comment mode in `[Comments]`; formatter in `[Format]`, or delete it if the project cannot have one; optional `[Forms]` rule), and add only rules the user explicitly states as standing rules.
> - Section 5: replace the sample commands with the project's real build, test, lint, and run commands.
>
> Until this notice is removed, treat every entry below as unverified. When done, delete this notice block (from `TEMPLATE-NOTICE:START` to `TEMPLATE-NOTICE:END`) and tick this file in the setup checklist of `CLAUDE.md`.
<!-- TEMPLATE-NOTICE:END -->

This file indexes current project architecture and explicit standing user rules for Claude Code. It is imported into `CLAUDE.md`, so it is loaded in every session: keep it compact. It is not a transcript, feature specification, backlog, or changelog. Subsystem references describe implementation; they do not establish user mandates. Apply the memory policy in [agent-persistence.md](rules/agent-persistence.md) before adding anything.

> **Bootstrap Note**: When initializing a new project, populate this file during discovery using `.claude/skills/project-audit/SKILL.md` (`/project-audit`).

---

## 1. Project Overview & Architecture
<!-- Populate with the project summary, runtime, and high-level architectural purpose -->
- **Ecosystem & Stack**:
  - **Runtime & Language**: <!-- e.g., TypeScript / Node.js 22, Rust 2021, Python 3.12, Go 1.22 -->
  - **Framework / Core Libraries**: <!-- e.g., Next.js 15, React 19, FastAPI, Tokio, Gin -->
  - **Package Manager**: <!-- e.g., pnpm pinned in package.json, cargo, poetry -->
  - **Database / Storage**: <!-- e.g., PostgreSQL, SQLite, Redis, Prisma, Diesel -->
- **Primary Design Pattern**:
  - <!-- e.g., Clean Architecture, Modular Monolith, Hexagonal Architecture, Event-Driven -->
- **Core Entrypoints**:
  - <!-- e.g., Client: `src/main.tsx`, Server: `src/server.ts`, CLI: `src/cli.ts` -->

---

## 2. Technical Sectors & Active Claude Code Agents
| Sector / Domain | Agent (`.claude/agents/`) | Dedicated Skill (`.claude/skills/`) | Scope / Target Files |
| :--- | :--- | :--- | :--- |
| **Workspace Orchestration** | Main session (`CLAUDE.md`) | `project-audit`, `agent-management`, `git-workflow` | Whole repository, task triage & cross-domain coordination |
| **UI & Frontend Architecture** | `ui-architect.md` | `canonical-design`, `code-structure` | `src/components/*`, `src/views/*`, `src/theme/*` |
| **Backend & Systems** | `backend-architect.md` | `canonical-design`, `code-structure` | `src/api/*`, `src/services/*`, `src/models/*` |

---

## 3. Subsystem Architectural Deep Dives
<!-- Link deep-dive documentation stored in .claude/knowledge/<subsystem>.md -->
- [Project Structure, File Anatomy & Growth Rules](knowledge/project-structure.md) — **read before creating, moving, or splitting files.**
- [Subsystem Documentation Template](knowledge/templates/subsystem-deep-dive-template.md)
<!-- Add active subsystems as the project grows, e.g.:
- [Client State Store & Hydration](knowledge/client-state.md)
- [Authentication & Session Lifecycle](knowledge/authentication.md)
-->

---

## 4. Explicit Standing User Rules

Record **ONLY** instructions explicitly intended to govern future work. Do not infer rules from individual feature requests, bug fixes, wording, or layout changes. For example, "every button must be circular" is a standing rule; "move this button" and "add a chat sound" are task requests.

- `[Memory]` Keep knowledge limited to explicit standing rules and verified architecture. Do not record task requests, inferred preferences, task approvals, completed-work reports, or incidental UI details.
- `[Git]` Commit mode: `ask` <!-- set during setup to `auto` (commit at the end of every task without asking) or `ask` (ask at the end of each task); `ask` until the user chooses -->. Commits use English Conventional Commits after the required validation; preserve unrelated edits and report the commit hash. Push only when authorized.
- `[Comments]` Comment mode: `free` <!-- set during setup to `free` (add comments where useful) or `never` (never add comments to the code); `free` until the user chooses -->. See the code comments rule in the central rule.
- `[Format]` Formatter: `not detected yet` <!-- set during setup to the exact commands, e.g. `pnpm exec prettier --write <files>` and `pnpm run format:check`; delete this rule if the project cannot have a formatter -->. Format only the files changed in each task, before validation and commit.
- `[Canonical UI]` Reuse shared components, CSS recipes, and design tokens across application surfaces. Standardize on canonical form controls.
- `[Canonical Code]` Centralize shared utilities (formatting, validation, HTTP clients) in the canonical helpers layer rather than writing ad-hoc local helpers.
- `[Structure]` Place files according to the folder map, compose them in the recorded anatomy for their kind, keep business logic out of components and pages (it lives in their hook, composable, service, or view model), keep routes thin, split files or group folders once they pass the recorded thresholds, and leave every sector a task touches better structured (small fixes in their own commit, larger ones proposed).
- `[Validation Scope]` Match checks strictly to actual impact according to the central validation matrix. Stop validation as soon as required checks pass; avoid speculative benchmarks or unrelated full suites.

---

## 5. Build, Test & Run Commands

<!-- List key project commands and scripts detected in project manifests -->

| Command | Purpose |
| :--- | :--- |
| `pnpm run dev` | Start development server / live reload |
| `pnpm run build` | Compile application assets / production build |
| `pnpm run test` | Run behavioral unit and integration regressions |
| `pnpm run lint` | Static code analysis and formatting checks |
| `pnpm run format` | Apply the project formatter (run on changed files only) |

*Choose checks with the [central validation matrix](rules/agent-persistence.md#2-runtime--impact-based-build-validation). Stop after applicable checks pass.*
