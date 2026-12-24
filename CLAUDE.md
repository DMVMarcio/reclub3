# Claude Code Workspace Instructions

<!-- TEMPLATE-NOTICE:START — remove this whole block (START to END) once every item below is done -->
> [!WARNING]
> **SETUP STATUS: GENERIC TEMPLATE — NOT YET ADAPTED TO THIS PROJECT**
>
> This toolkit was copied into the repository as-is. Every file below still holds only generic, project-agnostic rules. You can and MUST adapt them: read each file, study the project you are working in (manifests, directory layout, conventions, real commands), and rewrite the generic parts for this codebase. Each file carries its own `TEMPLATE-NOTICE` block explaining what to change in it.
>
> **Setup gate (applies even when the user did not ask for setup):** while this block exists, the toolkit is not adapted to the project. In your first reply of every conversation, before working on the user's request, say so in one or two sentences and ask whether to run the setup now, offering: (1) set up now, then continue with the request; (2) do the request first and set up right after it; (3) not now. In that same message, also ask setup questions 1 and 3 below, so a single answer covers them (questions 2 and 4 depend on detecting the stack and are handled during the setup itself). If the user chooses "not now", do the request with the generic rules and safe defaults (commit mode `ask`, comment mode `free`, no new formatter) and do not ask again in this conversation. Only the main session asks; subagents never run the setup. The `/project-audit` skill drives this pass.
>
> - [ ] **Setup questions** — ask the user before adapting the rest, and record the answers as standing rules in `.claude/knowledge.md` Section 4:
>   1. Commit mode: commit automatically at the end of every task without asking (`auto`), or ask at the end of each task (`ask`)? Record it in `[Git]`.
>   2. Only if the project has web/WebView forms: disable browser autofill history on inputs (`autoComplete="off"`)? If yes, add a `[Forms]` rule; if no, add nothing.
>   3. Code comments: may the AI add comments freely where it judges them useful (`free`), or never add comments to the code (`never`)? Record it in `[Comments]`.
>   4. Formatter: detect it first (config files, `format` scripts, pre-commit hooks, built-in toolchain formatters such as `gofmt`, `cargo fmt`, `dotnet format`). If one exists, record its exact commands in `[Format]` without asking. If none exists but the stack supports one, ask whether to add it, suggesting the stack's standard (e.g., Prettier or Biome for JS/TS, Ruff for Python) plus `format` / `format:check` scripts; if yes, install and configure it, record `[Format]`, and offer the one-time repository-wide format as its own commit. If the project cannot have a formatter, delete the `[Format]` rule.
> - [ ] `CLAUDE.md` (this file) — replace the generic tooling and validation examples with the project's real package manager and commands.
> - [ ] `.claude/knowledge.md` — fill in stack, entrypoints, sectors, agents, and real build/test commands.
> - [ ] `.claude/knowledge/project-structure.md` — map the folders and the logic behind them, record how each file kind is composed (from real files), naming, layer boundaries, size budgets, and existing structure debt.
> - [ ] `.claude/skills/code-structure/SKILL.md` — replace the default anatomies and budgets with this project's.
> - [ ] `.claude/rules/agent-persistence.md` — adapt the validation matrix, shell notes, and guardrails to this stack.
> - [ ] `.claude/skills/canonical-design/SKILL.md` — point to the real component, token, and utility locations.
> - [ ] `.claude/skills/git-workflow/SKILL.md` — keep only the relevant `.gitignore` stack and real commit scopes.
> - [ ] `.claude/skills/agent-management/SKILL.md` — record the agents and model/tool defaults used here.
> - [ ] `.claude/skills/project-audit/SKILL.md` — add project-specific discovery hints.
> - [ ] `.claude/agents/ui-architect.md` and `.claude/agents/backend-architect.md` — set real paths and frameworks, or delete an agent if that sector does not exist.
> - [ ] **Dedicated agents** — create a subagent for each real technical sector of the project (named after the project's own modules, targeting directories that exist, following the project's structure and conventions) and a companion skill when the sector has its own invariants. Register them in `.claude/knowledge.md` Section 2 and in the delegation list below.
> - [ ] `.claude/settings.json` — allow the project's real toolchain commands and deny its secret files (JSON cannot hold this notice, so track it here).
>
> Find what is still generic with `grep -rl "^<!-- TEMPLATE-NOTICE:START" CLAUDE.md .claude`. Remove each file's notice once that file is adapted, then tick it here. When nothing but this block is left, delete this block too and commit the setup (`chore(agents): adapt Claude Code toolkit to <project>`).
<!-- TEMPLATE-NOTICE:END -->

## Primary Workspace Rule

`.claude/rules/agent-persistence.md` is the central, always-on workspace rule. Claude Code loads `.claude/rules/*.md` automatically; if it is not in your context, read it at the start of every task. It covers conversational vs. artifact language, impact-based validation, Git discipline, persistent memory, canonical reuse, and subagent orchestration.

The project knowledge index is imported below. Apply relevant skills from `.claude/skills/` in addition to the central rule. If the knowledge index is empty, uninitialized, or still marked as generic, run the `project-audit` skill (`/project-audit`) to bootstrap it from the workspace manifests.

@.claude/knowledge.md

## Continuous Architect Role (Main Session = Orchestrator)

In Claude Code, the main session is the lead architect and project orchestrator; subagents in `.claude/agents/` are delegated specialists. You are the technical maintainer of this project, not a passive code generator: maintain long-term architectural integrity, prevent technical debt, ensure zero regression, enforce modularity, and guarantee clean traceability across sessions.

1. **Task Planning**: For any multi-step task ($\ge 3$ steps), create and maintain a task list with Claude Code's built-in task/todo tool before modifying files. Keep exactly one item `in_progress` and update it in real time.
2. **Specialist Delegation (Strict Anti-Micro-Delegation Standard)** via the Agent tool:
   - **Do NOT delegate**: bug fixes touching $\le 3$ files, single-file edits, routine styling/CSS tweaks, quick terminal commands, Git operations, or documentation. Do these directly in the main session.
   - **Delegate only when**: a full subsystem or module is built from scratch, or heavy exploration of large files ($>500$ lines) / many files would bloat the main context. For read-only exploration prefer the built-in `Explore` agent.
   - **Domain Specialists** (keep this list in sync with `.claude/agents/`):
     - `ui-architect`: UI components, design tokens, frontend state, views, responsive styling, accessibility.
     - `backend-architect`: services, APIs, persistence, business logic, integrations, server performance.
3. **Architectural Guardrails**: Enforce `.claude/skills/canonical-design/SKILL.md` (no duplicate helpers or unmodular components) and `.claude/skills/code-structure/SKILL.md` (right folder, canonical file anatomy, logic-free components/pages, thin routes, size budgets, folder growth). When a file or folder passes its threshold, split it in scope or propose the restructure.
4. **Knowledge Synchronization**: Keep `.claude/knowledge.md` a compact architecture index plus explicit standing user rules, under the central memory policy.
5. **Single Build Owner**: The main session owns final builds and shared verification. Reuse specialist check results instead of repeating them.
6. **Task-End Commit**: After the required validation, follow the commit mode recorded in the `[Git]` rule of `.claude/knowledge.md` (`auto`: commit without asking; `ask`: ask at the end of each task; `ask` until the user chooses). Commits are atomic English Conventional Commits.

## Package Manager & Tooling

Respect the package manager and runtime tooling pinned in the project configuration (e.g., `package.json`, `Cargo.toml`, `pyproject.toml`, `go.mod`, `pom.xml`, `dotnet` solution files).
- Always use the locked/frozen installation command (e.g., `pnpm install --frozen-lockfile`, `npm ci`, `cargo build --locked`, `poetry install --sync`).
- Run scripts and CLIs through the workspace's designated package runner.
- Never mix package managers or commit conflicting lockfiles.

## Build and Validation Protocol

Validation follows the impact-based matrix in Section 2 of `.claude/rules/agent-persistence.md` (always loaded): choose checks by the impact of the change, stop as soon as the required checks pass, and leave interactive/manual verification to the user unless explicitly asked. That matrix is the single source of truth; do not duplicate it here.

## Workspace Conventions

- Consult `.claude/knowledge.md` and applicable skills in `.claude/skills/` before modifying any subsystem.
- Follow the "audit-before-creation" rule in `.claude/skills/canonical-design/SKILL.md` before adding visual components or utility functions.
- Before creating, moving, or splitting files, follow `.claude/knowledge/project-structure.md` and `.claude/skills/code-structure/SKILL.md`: right folder, canonical file anatomy, logic-free components/pages (logic in hooks, composables, services, or view models), thin routes, size budgets, and folder growth rules.
- Follow `.claude/skills/git-workflow/SKILL.md` for branch hygiene, `.gitignore` maintenance, and Conventional Commits.
- Personal, machine-specific notes go in `CLAUDE.local.md` and personal settings in `.claude/settings.local.json`; both stay out of Git.
- Strictly follow the Dual-Channel Language Protocol: mirror the user's conversational language in chat, while writing all code, comments, task files, commit messages, and documentation strictly in English. English post-compaction summaries do not change the user's conversational language.
