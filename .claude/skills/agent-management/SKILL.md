---
name: agent-management
description: Governs the creation, frontmatter schema, tool scoping, prompt engineering, and drift detection of Claude Code subagents (.claude/agents/) and the main-session orchestrator defined in CLAUDE.md. Use this skill whenever creating, updating, auditing, or delegating to agents.
---

# Skill: Claude Code Agent Creation, Management & Validation

<!-- TEMPLATE-NOTICE:START — remove this whole block (START to END) once this file is customized -->
> [!WARNING]
> **GENERIC TEMPLATE — NOT YET CUSTOMIZED FOR THIS PROJECT**
>
> The schema below is generic and valid for any project, but the project-specific parts are still examples. You can and MUST edit this file after studying the project:
> - Replace the "Concrete vs. Vague" examples with real ones from this codebase (real libraries, real directories, real components).
> - Record the model and tool defaults this project actually wants for its agents (e.g., cheaper `model` for auditors, read-only `tools` for reviewers).
> - When you create dedicated agents for the project's sectors, follow the project's own structure and naming (one agent per real sector, target paths that exist).
>
> When done, delete this notice block (from `TEMPLATE-NOTICE:START` to `TEMPLATE-NOTICE:END`) and tick this file in the setup checklist of `CLAUDE.md`.
<!-- TEMPLATE-NOTICE:END -->

## Scope
Defines the Claude Code specification for custom subagents (`.claude/agents/<name>.md`) and the main-session orchestrator (`CLAUDE.md`), including tool scoping, domain-scoped system prompts, delegation rules, and drift validation against evolving codebases.

---

## 1. The Canonical Claude Code Subagent Schema
Every subagent lives in `.claude/agents/<agent-name>.md`: Markdown with a YAML frontmatter header. Claude Code discovers these files automatically (no registration file); restart the session or use `/agents` after adding one.

```markdown
---
name: <agent-name>            # lowercase, hyphenated, same as the file name
description: <When and why the main session should delegate to this agent. Be specific; this drives automatic delegation.>
tools: Read, Grep, Glob       # optional; omit to inherit all tools (including MCP). List only what the role needs.
model: inherit                # optional: sonnet | opus | haiku | inherit
skills:                       # optional: skills preloaded into the agent's context
  - <skill-name>
---

# System Prompt
You are the dedicated <Role Name> for this workspace. Your role is strictly focused on <domain scope>. You are invoked by the main session and report back to it.

# Context & Domain Scope
- Primary Target Directories: `path/to/subsystem/*`
- Associated Skill: `.claude/skills/<associated-skill-name>/SKILL.md`

# Operational Guidelines
1. Study existing project conventions, abstractions, and design tokens before mutating files.
2. Maintain strict compatibility with neighboring subsystems and public API contracts.
3. Follow the central memory policy: record only verified reusable architecture and explicit standing user rules in `.claude/knowledge.md`.
4. Return changed files, commands run, check results, and limitations. Do not commit; the main session owns the task-end commit.
```

---

## 2. Frontmatter Specification

| Field | Required | Description / Accepted Values |
| :--- | :--- | :--- |
| `name` | yes | Unique identifier, lowercase with hyphens. |
| `description` | yes | **Semantic trigger**: the main session reads it to decide when to delegate. Add "Use proactively when…" to encourage automatic delegation. |
| `tools` | no | Comma-separated tool list (e.g., `Read, Edit, Write, Grep, Glob, Bash`). Omit to inherit every tool. |
| `model` | no | `sonnet`, `opus`, `haiku`, or `inherit` (same model as the main session). |
| `skills` | no | Skill names to preload into the subagent's context. |

Shared permission rules (allow/ask/deny) live in `.claude/settings.json`, not in agent files.

---

## 3. The Main Session as Orchestrator (`CLAUDE.md`)
Claude Code has no "primary agent" file. The main session is the coordinator, and its role is defined in `CLAUDE.md`:
- Receives user requests, plans with the built-in task list, consults `.claude/knowledge.md`, enforces architectural guardrails, and delegates with the Agent tool.
- Keeps the **Domain Specialists** list in `CLAUDE.md` in sync with `.claude/agents/`.

### Progressive Evolution of the Orchestrator
1. **New Sectors Emerge**: When a new specialist (e.g., `auth-service`, `analytics-worker`) is created, add it to the delegation list in `CLAUDE.md` and to Section 2 of `.claude/knowledge.md`.
2. **Architectural Pivots**: When major libraries, frameworks, runtimes, or build pipelines change, reflect the new constraints in `CLAUDE.md` and in affected agents.
3. **Agent Retirement**: If a domain is deprecated, delete the agent file and remove its references so the main session stops delegating to it.

---

## 4. Validation Ownership & Delegation Principles
- **Strict Anti-Micro-Delegation Rule**: Never spawn a subagent for minor or localized work. The main session MUST handle directly:
  - Single-file edits or bug fixes touching $\le 3$ files.
  - Routine styling, text copy, or CSS token tweaks.
  - Running tests, package manager commands, linters, or Git operations.
- **Delegation Triggers**: Delegate *only* when the task crosses heavy domain boundaries or presents real context-pollution risk:
  - Full subsystem or module construction from scratch.
  - Heavy exploration of large files ($>500$ lines) or many files. For read-only searches prefer the built-in `Explore` agent.
  - Independent work items that can run in parallel without touching the same files.
- **Single Build Owner**: The main session owns final builds and shared verification. Specialists report results; the main session reuses valid results instead of repeating them.
- **Impact-Based Test Execution**: Specialist prompts must follow the central impact-based validation matrix; never run entire multi-subsystem suites when a focused test suffices.

---

## 5. Agent Concreteness & Drift Validation Protocol

As a codebase evolves, agents suffer from **Instruction Drift**. When auditing existing agents or creating new ones, validate them against:

### A. Concrete vs. Vague Guidelines Check
- ❌ **Vague**: "Write clean, readable code and follow best practices."
- ✅ **Concrete**: "Validate all incoming API payloads using `zod` schemas defined in `src/schemas/` before passing to services."
- ❌ **Vague**: "Style UI elements properly."
- ✅ **Concrete**: "Reuse tokens from `src/theme/tokens.css` and use the canonical `<Button variant='primary' />` component."

### B. Workspace Freshness & Drift Verification
1. **Path Validity**: Check that paths under `Primary Target Directories` exist on disk.
2. **Skill Existence**: Verify that every referenced skill exists in `.claude/skills/<name>/SKILL.md`.
3. **Tool Scoping**: Read-only auditors get only read tools (`Read, Grep, Glob`).
4. **Architectural Alignment**: Cross-reference agent guidelines against `.claude/knowledge.md` and the user's standing rules.
5. **Template Leftovers**: Run `grep -rl "^<!-- TEMPLATE-NOTICE:START" CLAUDE.md .claude`; any hit is a file that is still generic and must be adapted.
