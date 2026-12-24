---
name: canonical-design
description: Enforces canonical component reuse, design system tokens, native host integration for mods/plugins, and backend utility centralization. Use this skill before creating or modifying visual components, game mods, or utility functions.
---

# Skill: Canonical Design & Code Reusability

<!-- TEMPLATE-NOTICE:START — remove this whole block (START to END) once this file is customized -->
> [!WARNING]
> **GENERIC TEMPLATE — NOT YET CUSTOMIZED FOR THIS PROJECT**
>
> This file still contains only generic, project-agnostic rules. You can and MUST edit it after reading it and studying the project you are working on:
> - Replace the generic directory examples (`components/common/`, `ui/`, `utils/`, `helpers/`, …) with the real locations of shared components, design tokens, and utilities in this project.
> - Name the canonical components actually in use (e.g., the real `Button`, `Select`, `Modal`), the token/theme files, and the styling system (CSS modules, Tailwind, styled-components, native UI kit…).
> - Delete sections that do not apply (e.g., "Host Integration" if the project is not a plugin/mod; "Visual Interfaces" if it has no UI) and add the project's own reuse rules.
>
> When done, delete this notice block (from `TEMPLATE-NOTICE:START` to `TEMPLATE-NOTICE:END`) and tick this file in the setup checklist of `CLAUDE.md`.
<!-- TEMPLATE-NOTICE:END -->

## Scope
Enforces the strict **"Audit-Before-Creation"** rule across visual user interfaces, host software extensions/plugins, and backend/core utilities.

---

## 1. Visual Interfaces (Web, Desktop, Mobile)

- **Audit Before Creation**: Before authoring a new visual element, inspect the codebase for existing reusable primitives (`components/common/`, `ui/`, `widgets/`, `shared/`). Never duplicate existing controls.
- **Design System Tokens**: Adhere strictly to defined CSS/styling variables and tokens:
  - Color palettes (backgrounds, surfaces, borders, text, accents, status/feedback).
  - Spacing scales (`gap`, `padding`, `margin`).
  - Typography scales (font sizes, line heights, weights).
  - Radii, shadows, and elevation levels.
  - Transition and animation constants.
- **Mandatory Componentization**:
  - If a required component does not exist, author it as a modular, parameter-driven, reusable unit inside the project's canonical UI directory.
  - Never author ad-hoc, throwaway visual primitives directly inside feature screens.
- **Standardized Control Families**:
  - **Buttons & Inputs**: Reuse primary button components (`<Button />`) and text inputs with standardized states (hover, focus, disabled, error).
  - **Selection Controls**: Replace raw unstyled browser selects with the project's canonical Select/Dropdown component with keyboard navigation, portal positioning, and smooth animations.
  - **Tooltips & Dialogs**: Reuse canonical accessible Modal and Tooltip components. Maintain focus trapping, focus restoration, backdrop dismissal, and Escape key handling.
  - **Form Autofill & History (opt-in)**: Only when `.claude/knowledge.md` records a `[Forms]` rule (asked at setup for web/WebView projects), set `autoComplete="off"` on inputs, textareas, and form elements to avoid unwanted browser history overlays.
- **Accessible Interaction & Focus**:
  - Maintain visible keyboard focus indicators across all interactive elements.
  - Provide accessible labels (`aria-label`, `aria-describedby`) for icon-only actions.
  - Ensure color contrast meets WCAG AA standards.
- **Smooth Motion & Presence Lifecycles**:
  - Reuse established easing curves and durations for enter and exit transitions.
  - Keep exiting overlays/dialogs mounted but inert until exit animations complete to prevent layout jumping or abrupt clipping.
  - Always respect `prefers-reduced-motion` settings.

---

## 2. Host Integration (Desktop Apps, Plugins, Mods, Extensions)

- **Authentic Platform Integration**: Extensions, plugins, and native desktop surfaces must blend seamlessly into the host environment's visual hierarchy and platform guidelines.
- **Ban on Invasive Overlays**: Avoid injecting arbitrary floating windows or unstyled alien overlays unless explicitly requested by the user.
- **Leverage Host APIs**: Prefer native OS and host platform capabilities (native context menus, system light/dark mode hooks, file pickers, accessibility APIs) over custom workarounds.

---

## 3. Backend, Core Logic & CLI Utilities

- **Centralized Shared Utilities**:
  - Never duplicate recurring helper functions (e.g., date formatting, string sanitization, cryptographic hashing, byte conversions, HTTP clients, validation helpers) in local module scopes.
  - Always search `utils/`, `helpers/`, `services/`, or `core/` first.
  - If a utility does not exist, abstract it into the canonical shared layer with proper unit test coverage and TypeScript/typed signatures.
- **Consistent Error Handling**:
  - Use centralized error types and custom exception hierarchies rather than throwing raw unformatted strings or ad-hoc errors.
  - Standardize error logging and user-facing error messages across all endpoints and services.
- **Single Source of Truth**:
  - Keep domain entities, types, and schema validations unified in designated schema or types directories rather than redefining inline shapes.
