# Multiplayer

## System Link

The original game exposes **Networking > Xbox System Link**. The host chooses **Create Game**, a city and a mode. **Cruise**
is the free-drive entry point. Guests use **Join** and refresh the list if the room is still being created.

The runtime opens IPv4 UDP sockets. The two ports observed during startup are 1000 and 1001. Leave `join_ip` empty for local
discovery. Setting it to the host's IPv4 address or hostname also sends discovery packets directly to that address. A virtual
LAN can route those packets between PCs. If the VPN adapter is different from Windows' default network route, set `bind_ip`
to **this player's own IPv4 address on that adapter** in `settings.toml` and restart the game. On the joining PC, set
`join_ip` to **the host's address on that network**. An empty `bind_ip` uses automatic selection.

Explicit binds and direct discovery worked on two loopback interfaces on the same PC, using `join_ip` on both copies.
The port also bound both UDP sockets to the local Radmin adapter. Discovery, replies and gameplay between two VPN peers still
need a two-PC test.

A public UDP tunnel needs verification of both discovery and gameplay, including how it maps multiple ports and return traffic.
The existing `join_ip` setting accepts an address or hostname. A relay that assigns a different public port needs a separate
endpoint design. Test private LAN and direct IP first.

### Two instances on one PC

Build with `./dev.ps1` and make sure the first profile exists. The test harness copies the build and profile into `out/test`.

```powershell
. ./tools/paths.ps1
$settings = @("renderer = 'd3d11'", "display_mode = 'windowed'", "join_ip = ''", "pause_on_focus_loss = false", "vsync = true", "fps_cap = 60")
./tools/scenarios.ps1 -Inputs @{ b0 = $cruiseHost; m2 = $cruiseGuest } `
    -Instances @{ b0 = 1; m2 = 2 } -Settings @{ b0 = $settings; m2 = $settings } -Shots 19,26
```

The host uses `out/test/b0/hdd` and `logs/mc3.log`. The guest uses `out/test/m2/hdd2` and `logs/mc3-2.log` inside its
copy. Both logs should reach lobby screen 38, and the host's screenshot in `out/shots/b0` should show the guest joining.
Both instances exited with code 0 after the two-player lobby check.

To start driving, set `$env:MC3_HURRY = '0'` and use `b0 = "$cruiseHost menu+30:start"`,
`m2 = "$cruiseGuest city+9:right_trigger:5"` and `-Shots 39,57,61,68`. The host stays parked while the guest accelerates.
Confirm that the road is visible in both copies and that the guest's car moves on the host too. The script log's `the city`
line appears before those checks. The test harness uses copies of the same profile, so it does not establish per-save
progression or distinct-player profile handling.

For an ordered race, use `$systemLink @32:a @45:dpad_down,dpad_right,a @46:a @47:a` on the host, then start from the lobby.
This selected Rites of Passage in San Diego. The two loopback copies drove the opening 16 seconds with both cars visible.

## PC party

Press **F10** on the keyboard or **LB + RB** on a controller to open the launcher-styled **Party** panel. Use **Host party**
to create a room for up to four players. On another PC, enter the host's IPv4 address and use **Join party**. The roster
shows each player's current screen, city, and `[Authority]` badge. When any member proposes a Career race, Arcade activity,
or city change, a live **Party Consent** overlay appears in the top-right corner where every player can accept
(**LB + A** / **F1**) or decline (**LB + B** / **F2**) without pausing or leaving the road. The host uses TCP port 31030
(and UDP port 31031 for shared NPC snapshots) and listens on `bind_ip` if set. Keep the game running to keep the
connection. The host leaving closes the room.

The party control connection (`MCP4` framed protocol over `TCP_NODELAY` with immediate dirty flushes and live RTT measurement) stays active across game screens (menu, loading, driving, paused, garage) and coordinates:

- **Synchronized race start barrier**: freezes both physics (`kFixedStep = 0`) and `RaceState::Update` (`0x1C3610`) while any peer is still loading or fading in (`!wide_picture::Loading() && [StageMgr+8] == 0`), then broadcasts an RTT-compensated `BarrierGo` so all players unfreeze together into the full **race intro cutscene**, **3-2-1 countdown**, and **GO!**.
- **Authoritative AI rival bots**: host broadcasts the exact AI opponent count and 352-byte vehicle block (`cfg + 0x274..0x3D4`) over `MCP4` and streams 40 Hz `MCB1` UDP physics snapshots (`pos`, `vel`, `ang_vel`, `quat`, `speed`, `hold_flags`) while guests suppress local AI thinking (`sub_001E4840`) and display full `POS X/N` totals including bots.
- **Co-op Career campaign & Arcade isolation**: selecting **Career** (**Carreira**) in System Link constructs genuine `CareerCruiseMode` (`mode = 1, kGameRules = 2`) with street race beacons, tournaments, roaming Hookmen rivals, native 3D player nameplates above remote cars (`0x1CB7D0`), full guest HUD and Large Map (`Back` / `NAV SYSTEM`), Career-only owned garage vehicle selection (`0x155280` / `0x18BA50`, with an automatic Class D starter loaner when `kCareerGarageCount == 0` and native trigger unlocking `0x27C110`/`0x279210`/`0x279370` after buying the 1st car), strict mutual Co-op per-save eligibility across all in-world launchers (`0x1D65C0`, `0x1D6680`, `0x1D8A10`, `0x1D1550`, `0x277990`), shared party-eligible events in `F10 -> Party` (allowing advanced players to start a friend's unlocked early-game events with automatic `0x26B8E0` helper fallback), synchronized event/tournament launches, and native Team Victory rewards (`CareerMgr::ReportResult(0)`). Non-Career modes (Circuit, Ordered, Unordered, CTF, Paint, Tag) run strictly as **Arcade** (`kGameRules = 1`, zero Career cash or save changes).
- **Authoritative 1:1 synchronized traffic (`MCT2`)**: enables the city traffic pack (`cfg + 0x10B`) and `TrafficMgr` across Co-op Career, Cruise, and multiplayer races (respecting `Traffic: None`). The host samples every visible car across all 48–64 `TrafficMgr` slots using MC3's native render-list visibility check (`sub_00092D20`) and broadcasts compact 30 Hz multi-chunk `MCT2` UDP packets (`<= 1026 bytes` per chunk, zero truncation); guests suppress local traffic AI driving and local distance-despawn (`sub_00080D10`), spawn/despawn exact matching models and paint variants natively (`0x6AE40` / `0x79AB0`, pre-validating lanes against `0x71F50`'s `0x22` mask), and interpolate every vehicle smoothly with host-clock alignment, cubic Hermite splines, and unit quaternion Slerp.
- **City authority & handoff**: automatically elects a driving member as city authority for shared NPCs and transfers authority to another driving peer whenever the current authority enters the garage or leaves the city.
- **Street garage access & live vehicle visual sync**: opens the native `anim_garagedoor` doors on approach (`dist < 22 m`) in multiplayer open cities (`mode 0` or `1`) and requires physically driving into the garage bay (`sub_001E2D60` local-player guard -> `sub_001E2F70`), transitions only the local player into the garage while other peers keep driving, skips the blocking 45-second System Link state barrier (`sub_001AD9D0`) and clears any sim hold lock (`[sim + 0x15C]`) on local return, restores the car outside the garage in ~2 seconds, and broadcasts the updated `0x108`-byte vehicle config (`VehicleUpdate`) over `MCP4` so remote peers seamlessly refresh the new car visually in 3D without disconnecting System Link or the Party.

Use `ReClub3.exe --party-host` or `ReClub3.exe --party-join=192.0.2.10` to open a party at launch. For local scripted tests, give
the host copy `bind_ip = '127.0.0.1'` and pass `-Party @{ b0 = 'host' }` to its scenario. Once the host is running, launch
the guest copy in a second scenario with `-Party @{ m2 = '127.0.0.1' }`. With `XBE_VERBOSE=1`, both logs show the roster's
presence changes, city authority transfers, and garage door transitions. Check the game screenshots to validate the scene
at the same time.

## Party activities

Keep party identity and membership in the PC process, above the guest's System Link lobby. The party has a host, a member list
and an activity revision. It stays active as an individual player moves through the front end, pause menu, loading screen or
city. Treat each Cruise, race or Arcade launch as a new activity of that party.

| Activity | Player experience | Implementation checkpoint |
| --- | --- | --- |
| Open city | Members enter the same city from the menu or rejoin an ongoing drive. They see the same traffic and pedestrians in areas they share. | System Link Cruise synchronizes players' cars. The tested San Diego Cruise created no traffic cars or pedestrian area. A shared NPC simulation needs a host and a way to spawn and update remote actors. |
| Career events | Anyone can propose an event available in their own save. Every member confirms before the party leaves the city and races against the same rivals. | Attach votes to a proposal and membership revision. Cancel or ask again after a membership change. Use one authority for each rival's state and results. Check the original event prerequisites and reward eligibility locally for each save. |
| Progression | Players with more progress can help members in earlier events. Each player sees the events and rewards appropriate to their own save. | Share event IDs, joined status and results. Keep unlocks, money and rewards in each player's own game. A guest can participate in an event without becoming eligible for its reward. Apply a confirmed result at most once per local activity. |
| Arcade | Propose an Arcade activity from the shared drive, then return to the city with the same party. | Reuse the activity transition for a race. Preserve membership while the guest loads and restore each local return point on exit or failure. |
| Garage | A member can enter a garage from the map and manage their vehicles while others continue driving. | Verify the street entrance and garage transition in each city and expose the native entrance to eligible multiplayer players. Keep city authority with a peer that is driving or transfer it before the current authority leaves the city. Restore the returning member's car and position at the garage, then send the current nearby actors. |

Prove membership and activity transitions over LAN before adding a public service. An optional rendezvous can advertise a
room with a short room code or exchange reachable endpoints (UDP hole punching). A relay is a separate role for peers
behind strict NAT/CGNAT that cannot reach each other directly, forwarding Party (`31030`/`31031`) and System Link
(`1000`/`1001`) traffic without requiring VPN software. Neither role needs ownership of career saves or gameplay
simulation. (Parked for future work after LAN/VPN verification.)

Use a shared actor identifier and lifetime for each replicated vehicle or pedestrian. Keep rivals relevant throughout their
event. For city traffic and pedestrians, send updates for actors near each player and prioritize actors that may interact
with them. If the combined simulation and network budget requires fewer NPCs, reduce the shared population so players
still agree about the NPCs present. Validate spawn, movement, reactions and despawn on both peers while together and while
driving apart.
