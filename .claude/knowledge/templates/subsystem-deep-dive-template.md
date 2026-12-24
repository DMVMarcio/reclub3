# Subsystem Deep Dive: [Subsystem Name]

## 1. Architectural Scope & Purpose
- **Mission**: Concise summary of what this subsystem is responsible for.
- **Boundaries**: What is explicitly inside vs. outside this subsystem's responsibility.
- **Primary Files**:
  - Entrypoints: `path/to/entrypoint.ts`
  - Core Logic: `path/to/service.ts`
  - Contracts & Types: `path/to/types.ts`

---

## 2. Key Invariants & Contracts
- **Thread / Async Model**: (e.g., synchronous, async runtime, Web Workers, single-threaded event loop).
- **State Management & Lifecycle**: How state is initialized, updated, hydrated, and torn down.
- **Data Flow & Events**: Sequence of operations during primary execution flows.

---

## 3. Interfaces & External Integration Points
- **Consuming Subsystems**: Which layers call into this subsystem.
- **Downstream Dependencies**: External APIs, databases, native OS hooks, or hardware resources consumed.

---

## 4. Error Handling & Recovery Strategies
- **Failure Modes**: How invalid inputs, dropped connections, or resource exhaustion are handled.
- **Fallback / Teardown**: Graceful degradation paths, retry mechanisms, or fallback policies.

---

## 5. Non-Obvious Constraints & Known Gotchas
- Document verified technical quirks, platform limitations, or non-obvious invariants that future maintainers must respect.
- Do **NOT** record benchmark snapshots, task approval logs, or historical bug timelines here.
