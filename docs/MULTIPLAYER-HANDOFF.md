# Multiplayer Handoff

> Kept for the record. It describes an earlier state: see [Multiplayer](MULTIPLAYER.md) and [STATUS](STATUS.md).

## Requested scope

- Revive native multiplayer for the Windows recompilation. Support direct LAN and virtual LAN, including setups such as
  Radmin, Hamachi and ZeroTier. Consider playit or an optional peer rendezvous only after testing connectivity between PCs.
- Keep a party together from the main menu, pause menu and active game while individual members load or change scenes.
- Share the open city with synchronized traffic, AI rivals and pedestrians, with a smaller shared population if needed.
- Propose career races and start only after every party member confirms. Keep availability, unlocks and rewards tied to each
  player's local save. Let advanced players join earlier events without bypassing those prerequisites or granting ineligible rewards.
- Let the party launch an Arcade activity from a career drive and return to the city together.
- Make the garages on the city maps accessible from the street. A player should be able to enter and manage their vehicles
  while others continue driving, then return to the shared city. This includes the party owner. Check the user's observation
  that the original multiplayer may leave the garage doors closed.

## Implemented and verified

| Commit | Result |
| --- | --- |
| `82a4cad` | Added reproducible two-instance System Link tests and documented the original lobby. |
| `ebd92b4` | Fixed the first-frame Cruise stall. The litter effect was walking the stale pedestrian graph after the front end. `pavements.cpp` now follows the live owner. Two cars drove in San Diego on D3D12, D3D11 and Vulkan. |
| `e911974` | Added `bind_ip` for selecting a local System Link interface. Two explicit loopback addresses used reciprocal `join_ip` settings successfully. Both UDP ports bound to the local Radmin adapter. A real VPN peer is still needed to test cross-PC play. |
| `672b40e` | Added the F10 Party tab and a separate TCP room for up to four members. Three copies on one PC kept one roster while its owner stayed in the garage and two members played the same Cruise. One driver paused and returned while the other kept driving. Departure and host-close detection were also tested. |

The PC party carries membership and presence. The two drivers used the original System Link lobby separately. The garage
player entered through the single-player front end. Tests did not transition an active Cruise player through a garage door
and back into their drive. The opening 16 seconds of Rites of Passage worked on loopback with both cars visible, but no
results screen or rewards were reached. Network copies used the same source profile. See [Multiplayer](MULTIPLAYER.md) for
settings, launch flags and test procedures.

## Where to resume

1. **Garage entrance.** In San Diego, Career opened the large map on Back (screen 49) and showed the garage marker.
   Back left the tested System Link Cruise HUD unchanged. The garage exterior and door already exist in both city scenes.
   The door prop `s_prop_anim_garagedoor_01x` near the Cruise spawn was at approximately `(379.85, 0.15, -86.69)`.
   The host spawned near `(403.8, 0.2, -32.8)` facing toward it. The last Cruise test parked there and photographed the door
   from a distance. Drive to the same trigger from Career and Cruise and check the animation and transition before changing
   any gates. The `GarageRequested` guest object is constructed at `0x267940`. Its existence does not identify the door's
   trigger or establish why Cruise does not enter the garage. A local garage visit must preserve the party and the driving
   peers' city authority. Test a regular member and the peer hosting the drive.
2. **NPC ownership.** The tested Cruise had no traffic drawings and no live pedestrian area. The original Arcade and Career
   tests had both. `city_parts.h`, `race_cars.cpp` and the pedestrian code expose the existing actor layouts. Establish spawn,
   update and despawn on both peers for each NPC type. Give one peer authority for shared movement and reactions. Independent
   copies of local AI are insufficient. Rival behavior and traffic synchronization in native races remain unverified.
3. **Activities and saves.** Extend the party beyond presence once it can drive real game transitions. Key each proposal to
   its activity and current membership, collect unanimous acceptance and preserve the room during the transition. Inspect
   the local map, event prerequisites and native result/reward path before applying per-save rewards. Test two distinct
   profiles with different progress, Arcade launched from a drive, and restoration of each player's return point.
4. **Network coverage.** Use two PCs for verification. Radmin was open locally and the interface bound successfully. Get
   the current IP from that adapter instead of copying a personal IP into Git. Verify discovery, return traffic, a shared
   drive and the party connection before considering a rendezvous or relay.

## Workspace and evidence

- Master has no remote. The earlier cursor, low-mist headlight and foliage changes are `9e3dea7`, `bedb334` and `8cb7823`.
  Leave worn asphalt, animated signage and intermittent rain pending until the user requests them.
- Read `CLAUDE.md`, `.claude/knowledge.md` and the relevant rules and skills. Chat in Brazilian Portuguese. Code, comments,
  commits and docs are in English. Build through `./dev.ps1` in PowerShell 7. Confirm guest addresses with `tools/xdis.py`.
- Use `out/test/b0`, `m2` and `ra` with at most three copies and 5% volume. Use scripted input and leave the user's physical
  mouse, keyboard and focus alone. Close only test processes you started. Treat release settings, saves and captures as read-only.
- Local evidence in `out/shots/`: `cruise-fixed-d3d12.png`, `cruise-fixed-d3d11.png`, `cruise-fixed-vulkan.png`,
  `cruise-direct.png`, `party-shared-cruise.png`, `native-race.png` and `garage-nav-compare.png`. Per-copy logs and numbered
  screenshots are overwritten by subsequent runs. `out/network_world.py` is an ignored, read-only probe of the current test
  processes. Read it before reusing it. Do not commit game data, saves, captures, logs or these local helpers.
- The last inspection finished with `Exit (0)` for all three copies. No test is left running. Stage explicit paths with
  `out/stage.sh`, read the gitleaks result, commit separately and never push.
