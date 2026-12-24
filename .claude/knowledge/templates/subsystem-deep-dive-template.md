# Subsystem Deep Dive: [Subsystem Name]

## 1. Architectural Scope & Purpose
- **Mission**: Concise summary of what this subsystem is responsible for.
- **Boundaries**: What is explicitly inside vs. outside this subsystem's responsibility.
- **Primary Files**:
  - Entrypoints: `src/common/topic.h`
  - Core Logic: `src/game/topic.cpp`
  - Contracts & Types: `guest addresses, structures`

---

## 2. Key Invariants & Contracts
- **Thread / Async Model**: (e.g., the title thread, the render thread, the sound output thread).
- **State Management & Lifecycle**: How state is initialized, updated, and torn down, on the host and in guest memory.
- **Data Flow & Events**: Sequence of operations during primary execution flows.

---

## 3. Interfaces & External Integration Points
- **Consuming Subsystems**: Which layers call into this subsystem.
- **Downstream Dependencies**: XDK functions, host APIs, guest addresses, or files consumed.

---

## 4. Error Handling & Recovery Strategies
- **Failure Modes**: How bad settings, missing files, or unknown states are handled.
- **Fallback**: What happens when the feature is off or unavailable; the original behavior must remain.

---

## 5. Non-Obvious Constraints & Known Gotchas
- Document verified technical quirks, platform limitations, or non-obvious invariants that future maintainers must respect.
- Do **NOT** record benchmark snapshots, task approval logs, or historical bug timelines here.
