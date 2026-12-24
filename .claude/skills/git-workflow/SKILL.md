---
name: git-workflow
description: Governs what may enter the repository, .gitignore upkeep, staging, secret scanning, and Conventional Commits with this project's scopes. Use this skill when managing ignore files or committing changes.
---

# Skill: Git Workflow & Repository Management

## Scope
What may be versioned, secret prevention, and atomic Conventional Commits (commit mode `auto`).

---

## 1. What Stays Out of the Repository
`.gitignore` already covers these; keep it that way when paths change:
- **Game content and derivatives**: `/assets/`, `/generated/`, `/captures/`.
- **Inputs and toolchains**: `/archives/`.
- **Outputs and run-time files**: `/out/`, `*.exe`, `*.pdb`, `*.obj`, `*.zip`, `settings.toml`, `/logs/`, `/hdd/`, `/CrashDumps/`.
- **Local files**: `__pycache__/`, `CLAUDE.local.md`, `.claude/settings.local.json`, editor folders.

`config/game.toml` is versioned: it holds addresses and names only. Branch: `master`; no remote is configured and no hooks are installed.

---

## 2. Public Repository Safety & Secret Prevention

Before staging files with `git add`:
1. **Content & Path Inspection**: check `git status --short` and the diff. Nothing extracted from the game, no personal paths, no logs or dumps.
2. **Line endings**: `.gitattributes` normalizes them; "LF will be replaced by CRLF" warnings are expected. `*.bat` stays CRLF.
3. **Staged review**: `git diff --cached --check` (upstream files in `sdk/` may report their own whitespace; do not fix them).
4. **Secret scan**: `gitleaks git . --pre-commit --staged --redact=100 --no-banner`. Read the result **before** running `git commit`, never in the same chained command. Reviewed false positives go in `.gitleaksignore` with a reason.
5. **Identity**: use the Git identity configured by the user; do not change it. Before a first push to a public host, remind the user that the commit e-mail becomes public.

---

## 3. Conventional Commit Standards

All commits must follow the **Conventional Commits** specification strictly in **English**:

### Structure
```text
<type>(<scope>): <short imperative description>

[optional body explaining motivation and technical approach]
```

### Types
- `feat`: A new user-facing feature or API capability.
- `fix`: A bug fix or error correction.
- `refactor`: Code restructuring without functional or contract changes.
- `chore`: Tooling, build pipeline, dependency bumps, or `.gitignore` adjustments.
- `docs`: Documentation, agent rules, or markdown guide updates.
- `test`: Adding or modifying automated unit/integration tests.
- `perf`: Performance optimization.
- `style`: Formatting, whitespace, or lint-only fixes without semantic change.

### Scopes
`game` (`src/game`), `input`, `app` (`src/common`), `runtime`, `gpu`, `audio`, `net`, `kernel` (`sdk/runtime`), `recomp` (`config/game.toml`, recompiler), `tools`, `build`, `agents` (`CLAUDE.md`, `.claude`), `structure`.
Examples: `fix(gpu): draw signed blends in two passes`, `feat(game): interpolate the camera between steps`.

### Task-End Commit Protocol
- Mode `auto`: at the end of every task that modifies files, validate, stage only the task's changes, scan, commit, and report the hash.
- One task, one atomic commit. An SDK patch, an SDK update, formatting, and structural moves are always commits of their own.
- Never push unless the user explicitly authorizes it.
