# Project Structure, File Anatomy & Growth Rules

<!-- TEMPLATE-NOTICE:START — remove this whole block (START to END) once this file is customized -->
> [!WARNING]
> **STATUS: NOT YET EDITED — GENERIC TEMPLATE**
>
> This file has not been filled in for this project yet; the content below is placeholders and examples, not facts. You can and MUST fill it in after studying the project, following Section 6 of `.claude/skills/code-structure/SKILL.md`:
> - Section 1: map the real folders and the logic behind each one.
> - Section 2: derive the real internal order of each file kind from 3–5 existing files (components, hooks/composables, routes, services, tests, …).
> - Sections 3–5: record real naming, colocation, layer boundaries, and size budgets.
> - Section 6: list oversized files and overgrown flat folders that already exist.
>
> Until this notice is removed, nothing below is verified.
>
> When done, delete this notice block (from `TEMPLATE-NOTICE:START` to `TEMPLATE-NOTICE:END`) and tick this file in the setup checklist of `CLAUDE.md`.
<!-- TEMPLATE-NOTICE:END -->


Verified reference for **where files live and how they are composed**. Read it before creating, moving, or splitting files; apply it with `.claude/skills/code-structure/SKILL.md`. Keep it factual and current; it is not a task log.

---

## 1. Folder Map & Logic
| Path | Purpose / what belongs here | Organization |
| :--- | :--- | :--- |
| `src/components/` | <!-- e.g., Reusable presentational components shared by 2+ features --> | <!-- by type / by feature / flat --> |
| `src/features/<feature>/` | <!-- e.g., Everything specific to one feature: views, hooks, services, styles --> | <!-- by feature --> |
| `src/hooks/` | <!-- e.g., Hooks shared by 2+ features; feature-only hooks live in the feature --> | <!-- grouped by domain --> |
<!-- Add one row per meaningful folder. Explain the logic, not just the name. -->

---

## 2. File Anatomy by Kind

### UI Component — `<!-- glob, e.g., src/**/*.tsx -->`
<!-- Ordered list derived from real files, e.g.:
1. Imports (external → internal → styles)
2. Props type
3. Call to its hook (`useChatPanel`); no business logic in the component
4. Early returns
5. JSX
Reference files: `src/features/chat/ChatPanel.tsx`
-->

### Hook / Composable — `<!-- glob -->`
<!-- Ordered list + reference files -->

### Route / Controller — `<!-- glob -->`
<!-- Ordered list + reference files -->

### Service / Use Case — `<!-- glob -->`
<!-- Ordered list + reference files -->

### Test — `<!-- glob -->`
<!-- Ordered list + reference files -->

<!-- Add or remove kinds to match the project (stores, models, migrations, workers, scripts, …). -->

---

## 3. Naming & Colocation
- **File names**: <!-- e.g., PascalCase components, camelCase hooks prefixed with `use` -->
- **Suffixes**: <!-- e.g., `.service.ts`, `.routes.ts`, `.test.ts` -->
- **Colocation**: <!-- e.g., styles and tests next to the component; one folder per component when it has 2+ files -->
- **Page-specific components & hooks**: <!-- e.g., mirrored tree: page `pages/auth/login` → `components/pages/auth/login/`, hooks/composables in the framework's folder mirrored the same way (e.g., `hooks/pages/auth/login/`, Nuxt `composables/pages/auth/login/`); `components/` outside `pages/` holds shared components only. Or colocated: `pages/<page>/components/`, `pages/<page>/hooks/`. -->
- **View logic units**: <!-- where the logic of components and pages lives (views never hold it), e.g., React: `use<Name>` hook next to the component; Nuxt: `composables/pages/<route>/use<Name>.ts`; Angular: `<name>.service.ts`; mobile: `<Name>ViewModel` -->
- **Entry files / barrels**: <!-- e.g., each feature exposes `index.ts`; no barrels inside `components/` -->

---

## 4. Layer Boundaries (Dependency Direction)
<!-- e.g., view → hooks → services → apiClient; route → useCase → repository. Features never import another feature's internals. -->

---

## 5. Size Budgets & Growth Thresholds
| Kind | Split the file when | Group into subfolders when |
| :--- | :--- | :--- |
| Component / Page | <!-- e.g., > 250 lines, or any logic that belongs in its hook/composable --> | <!-- e.g., 2+ files for one component --> |
| Hook / Composable / View model | <!-- e.g., > 200 lines or 2+ responsibilities --> | <!-- e.g., 3+ hooks with the same domain prefix --> |
| Route / Controller | <!-- e.g., > 150 lines or contains business rules --> | <!-- e.g., > 10 route files --> |
| Service / Use case | <!-- e.g., > 400 lines or 2+ responsibilities --> | <!-- e.g., 3+ services for one domain --> |
| Utils / Helpers | <!-- e.g., > 300 lines or unrelated helper groups --> | <!-- e.g., 3+ helper files on one topic --> |
| Test | <!-- e.g., > 500 lines or tests for 2+ units --> | <!-- e.g., mirrors the source tree --> |
| Script / Docs / Styles | <!-- e.g., > 300 lines or 2+ independent topics --> | — |
| Any other file (safety net) | <!-- e.g., > 500 lines: evaluate; > 1,000: split --> | — |
| Folder (any) | — | <!-- e.g., > 10–12 files from different units --> |

<!-- Add or remove rows to match the file kinds this project has. Excluded from budgets: generated files, lockfiles, vendored code, migrations, snapshots, data/fixtures. -->
Defaults for kinds not listed here: the "Default Size Budgets" table in `.claude/skills/code-structure/SKILL.md`.

---

## 6. Known Structure Debt
<!-- Observed, not yet fixed. Agents resolve small entries in sectors they work on ("Leave the Sector Better" in the code-structure skill). One line each, e.g.:
- `src/apps/` is flat with 18 files from 7 apps; proposed: `src/apps/<app>/`.
- `src/pages/Dashboard.tsx` is 900 lines; data fetching should move to `useDashboardData`.
Remove entries once fixed. -->
