---
name: git-workflow
description: Governs repository initialization, stack-specific .gitignore creation, staging, and Conventional Commit execution. Use this skill when initializing Git, managing ignore files, or committing code changes.
---

# Skill: Git Workflow & Repository Management

<!-- TEMPLATE-NOTICE:START — remove this whole block (START to END) once this file is customized -->
> [!WARNING]
> **GENERIC TEMPLATE — NOT YET CUSTOMIZED FOR THIS PROJECT**
>
> This file still contains only generic, project-agnostic rules. You can and MUST edit it after reading it and studying the project you are working on:
> - Keep only the `.gitignore` stacks this project uses and add its real generated/output paths.
> - Record the project's branch conventions (default branch, protected branches) and commit scopes that match its modules (e.g., `feat(api):`, `fix(ui):`).
> - Mention the secret-scanning and pre-commit tools actually installed (Gitleaks, Husky, lefthook, pre-commit…) and remove the ones that are not.
> - Make sure `CLAUDE.local.md` and `.claude/settings.local.json` are ignored (personal, machine-specific files).
>
> When done, delete this notice block (from `TEMPLATE-NOTICE:START` to `TEMPLATE-NOTICE:END`) and tick this file in the setup checklist of `CLAUDE.md`.
<!-- TEMPLATE-NOTICE:END -->

## Scope
Governs repository initialization, automated `.gitignore` scaffolding across multiple tech stacks, secret prevention, and atomic Conventional Commit execution (in the commit mode chosen at setup).

---

## 1. Stack-Specific `.gitignore` Generation
Before running `git add` or committing in a new repository, ensure a proper `.gitignore` exists that covers the detected technology stack:

- **Web / Node.js / TypeScript**:
  `node_modules/`, `dist/`, `build/`, `.next/`, `.nuxt/`, `coverage/`, `.env`, `.env.*.local`, `*.log`, `.turbo/`
- **Rust / Systems**:
  `target/`, `Cargo.lock` (for libraries, or tracked for binaries), `*.rs.bk`, crash dumps
- **Python / Backend**:
  `.venv/`, `env/`, `__pycache__/`, `*.pyc`, `*.pyo`, `.pytest_cache/`, `.mypy_cache/`, `.ruff_cache/`, `dist/`, `*.egg-info/`, `.env`
- **Go**:
  `bin/`, `dist/`, `*.exe`, `vendor/` (unless vendored), `coverage.out`
- **C# / .NET**:
  `bin/`, `obj/`, `*.user`, `*.suo`, `.vs/`, `TestResults/`
- **Java / Kotlin**:
  `target/`, `build/`, `.gradle/`, `*.class`, `*.jar`, `*.war`
- **Mobile (React Native, Flutter, Swift, Android)**:
  `.gradle/`, `Pods/`, `DerivedData/`, `build/`, `*.apk`, `*.aab`, `*.ipa`, `*.keystore`, `.flutter-plugins`
- **Game Engines & Host Plugins**:
  Base engine binaries, third-party stock assets, engine crash dumps, local user cache. Track strictly plugin/mod source code, manifests, and project assets.

---

## 2. Public Repository Safety & Secret Prevention

Before staging files with `git add`:
1. **Content & Path Inspection**:
   - Inspect all proposed changes with `git diff` or `git status`.
   - Never commit `.env` files with live credentials, private tokens, API keys, password hashes, or certificates.
   - Never commit local build/debug logs, diagnostic dumps, IDE configurations (`.idea/`, `.vscode/settings.json`), or OS thumbnails (`Thumbs.db`, `.DS_Store`).
   - Sanitize example configuration files to use obvious placeholders (e.g., `DATABASE_URL=postgres://user:password@localhost:5432/mydb`).
2. **Author & Identity Privacy**:
   - Verify that Git committer credentials use the contributor's GitHub `noreply` email address if privacy is desired.
3. **Staged Diff Review**:
   - Run `git diff --cached --check` to catch trailing whitespaces, merge conflicts, or unexpected binary blobs.
   - When tools like Gitleaks are available, run secret detection on staged files (`gitleaks git . --pre-commit --staged --redact=100 --no-banner`).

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

### Task-End Commit Protocol
- The commit mode is chosen by the user during setup and recorded in the `[Git]` rule of `.claude/knowledge.md`:
  - `auto`: at the end of every task that modifies project files, run the required validation, stage the task's changes atomically, and commit before concluding the response. Report the commit hash and a brief summary.
  - `ask`: run the required validation, then summarize the changes and ask whether to commit. Commit only after a clear yes; otherwise leave the changes uncommitted and say so.
  - No mode recorded yet: behave as `ask`.
- Do not accumulate unrelated changes across tasks in one commit; one task, one atomic commit.
- Never push to remote branches unless explicitly authorized by the user.
