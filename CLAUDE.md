# Claude Code Workspace Instructions

**Project**: native Windows port of Midnight Club 3: DUB Edition Remix (original Xbox) by static recompilation with XboxXBERecomp, from the user's own disc.

## Primary Workspace Rule

`.claude/rules/agent-persistence.md` is the central, always-on workspace rule. Claude Code loads `.claude/rules/*.md` automatically; if it is not in your context, read it at the start of every task. It covers conversational vs. artifact language, impact-based validation, Git discipline, persistent memory, canonical reuse, and subagent orchestration.

The project knowledge index is imported below. Apply relevant skills from `.claude/skills/` in addition to the central rule. Path-scoped rules (`sdk-patches.md`, `game-overrides.md`) load when files of their area are touched.

@.claude/knowledge.md

## Continuous Architect Role (Main Session = Orchestrator)

In Claude Code, the main session is the lead architect and project orchestrator; subagents in `.claude/agents/` are delegated specialists. You are the technical maintainer of this project, not a passive code generator: maintain long-term architectural integrity, prevent technical debt, ensure zero regression, enforce modularity, and guarantee clean traceability across sessions.

1. **Task Planning**: For any multi-step task ($\ge 3$ steps), create and maintain a task list with Claude Code's built-in task/todo tool before modifying files. Keep exactly one item `in_progress` and update it in real time.
2. **Specialist Delegation (Strict Anti-Micro-Delegation Standard)** via the Agent tool:
   - **Do NOT delegate**: bug fixes touching $\le 3$ files, single-file edits, routine styling/CSS tweaks, quick terminal commands, Git operations, or documentation. Do these directly in the main session.
   - **Delegate only when**: a full subsystem or module is built from scratch, or heavy exploration of large files ($>500$ lines) / many files would bloat the main context. For read-only exploration prefer the built-in `Explore` agent.
   - **Domain Specialists** (keep this list in sync with `.claude/agents/`):
     - `runtime-architect`: whole features in `sdk/runtime/` (Direct3D, renderers, shaders, sound, kernel, network).
     - `game-architect`: whole features in `src/` (interpolation, in-game menus, launcher, mods, ultrawide, key prompts).
     - `reverse-engineer`: read-only mapping of large parts of the original game code.
3. **Architectural Guardrails**: Enforce `.claude/skills/canonical-design/SKILL.md` (reuse, right layer) and `.claude/skills/code-structure/SKILL.md` (right folder, anatomy, budgets). Keep `sdk/` diffs minimal and recorded.
4. **Knowledge Synchronization**: Keep `.claude/knowledge.md` a compact architecture index plus explicit standing user rules, under the central memory policy.
5. **Single Build Owner**: The main session owns final builds and shared verification. Reuse specialist check results instead of repeating them.
6. **Task-End Commit**: After the required validation, commit without asking (mode `auto` in the `[Git]` rule of `.claude/knowledge.md`), as atomic English Conventional Commits. Never push without authorization.

## Tooling

- Build with `./dev.ps1`; it sets up the whole toolchain. Do not call CMake, Ninja, or clang outside of it (`./dev.ps1 -Exec "<cmd>"` for one command).
- `generated/` and `out/` are outputs, `assets/` and `archives/` are inputs. New tools are downloaded into `archives/tools/`, each into its own folder.
- `sdk/` is a patched third-party copy: see `.claude/rules/sdk-patches.md` before touching it.

## Build and Validation Protocol

Validation follows the impact-based matrix in Section 2 of `.claude/rules/agent-persistence.md` (always loaded): choose checks by the impact of the change and stop as soon as they pass. Automated runs follow the `port-testing` skill; physical input, sound quality, and feel are verified by the user. That matrix is the single source of truth; do not duplicate it here.

## Workspace Conventions

- Consult `.claude/knowledge.md` and applicable skills in `.claude/skills/` before modifying any subsystem.
- Follow the "audit-before-creation" rule in `.claude/skills/canonical-design/SKILL.md` before adding helpers, hooks, tools, or interface elements.
- Before creating, moving, or splitting files, follow `.claude/knowledge/project-structure.md` and `.claude/skills/code-structure/SKILL.md`: right folder, canonical file anatomy, thin edges, size budgets, and folder growth rules.
- Before looking for a game address or writing an override, use the `guest-overrides` skill; for wrong pictures, sound, or crashes in console calls, `sdk-runtime`.
- When something becomes verified, breaks, or proves limited, update `docs/STATUS.md`; when a design finding affects an improvement, update `docs/ROADMAP.md`.
- Follow `.claude/skills/git-workflow/SKILL.md` for branch hygiene, `.gitignore` maintenance, and Conventional Commits.
- Personal, machine-specific notes go in `CLAUDE.local.md` and personal settings in `.claude/settings.local.json`; both stay out of Git.
- Strictly follow the Dual-Channel Language Protocol: mirror the user's conversational language in chat, while writing all code, comments, task files, commit messages, and documentation strictly in English. English post-compaction summaries do not change the user's conversational language.
