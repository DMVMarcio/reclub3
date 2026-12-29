# ReClub 3 Release Notes

Living changelog maintained continuously across chats and AI agents.

> **Rules for every agent & session:**
> - After every task that adds a feature, fixes a bug, or changes player-facing behavior, append a concise bullet under `## [Unreleased]` in the matching subsection (`Added`, `Changed`, `Fixed`, `Notes`).
> - Keep bullets short, clear, and player-facing (the launcher's auto-updater displays the first ~750 characters of the GitHub Release body).
> - Do **not** remove entries from `## [Unreleased]` until the version is tagged and published on GitHub Releases. At release time, rename `## [Unreleased]` to `## vX.Y.Z — YYYY-MM-DD`, insert a fresh empty `## [Unreleased]` above it, and follow [`.claude/knowledge/release-workflow.md`](../.claude/knowledge/release-workflow.md).
> - Never list internal-only refactors, unverified claims, or game assets.

---

## [Unreleased]

_Target version: `v1.0.2`_

### Added
- _(none yet)_

### Changed
- _(none yet)_

### Fixed
- Infinite black screen when returning to the menu from Career free roam (`FATAL: Heap overrun` while reloading `mcstrings_x.strtbl` into the retail 47 MB main heap; expanded to 64 MB within the 128 MB PC RAM pool).
- Multiplayer "Return to Lobby" double-triggered `sub_0018C1B0` on the host (and showed the guest toast to the host), and could bounce guests entering the city on a stale `lobby_seq`.

### Notes
- _(none yet)_

---

## v1.0.1 — 2026-12-28

### Added
- Authoritative batched 40 Hz (`MCB1`) UDP synchronization for multiplayer AI race bots, with guest local AI suppression (`sub_001E4840`), host-clock alignment, cubic Hermite position interpolation, quaternion Slerp orientation, real `phInertialCS` linear/angular velocity sync, and `phCollider::SetMatrix` (`0x2A35A0`) updates.

### Changed
- Remote human player smoothing now feeds native `sub_002C0540` sync targets (`[player + 0x90]` / `[player + 0xAC..0xB4]`) using sender timestamps and real `phInertialCS` velocity instead of overwriting `[body + 0x10]` raw.
- Default keyboard steering set to immediate response.
- Reverted Xbox physical RAM pool to 128 MB (after testing 256 MB) and fixed a gauge texture leak.

### Fixed
- Guest crash when the host disconnects (`ALT+F4`) during a race (`sub_002268D0` null player slot guard).
- Null player slot crash at race finish (`sub_001E9D70` / `sub_002C84D0`).
- Street garages could still be opened and entered during multiplayer races; now restricted to Cruise (`cfg + 0x18 == 0`).
- Disabled broken index-based ambient traffic/pedestrian pose overwriting on guests until deterministic actor-ID spawning exists.

### Notes
- Host and guests must run the same build (`v1.0.1` or newer) because AI bots use the `MCB1` UDP protocol on port `31031`.

---

## v1.0.0 — 2026-12-28

- Initial public release: ReClub 3 branding, Windows 10 / SSE2 compatibility, background GitHub Releases auto-updater, Photo Free Cam, and RecompLauncher manifest (`recomplauncher.json`).
