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

## Persistent party design

Keep party identity and membership in the PC process, above the guest's System Link lobby. The party has a host, a member list
and an activity revision. It stays active as an individual player moves through the front end, pause menu, loading screen or
city. Treat each Cruise, race or Arcade launch as a new activity of that party.

| Activity | Player experience | Implementation checkpoint |
| --- | --- | --- |
| Open city | Members enter the same city from the menu or rejoin an ongoing drive. They see the same traffic and pedestrians in areas they share. | Use System Link Cruise as the first shared city. Verify which actors and weather it already synchronizes. Give the host authority over locally simulated or missing NPCs. |
| Career events | Anyone can propose an event available in their own save. Every member confirms before the party leaves the city and races against the same rivals. | Attach votes to a proposal and membership revision. Cancel or ask again after a membership change. Use one authority for each rival's state and results. Check the original event prerequisites and reward eligibility locally for each save. |
| Progression | Players with more progress can help members in earlier events. Each player sees the events and rewards appropriate to their own save. | Share event IDs, joined status and results. Keep unlocks, money and rewards in each player's own game. A guest can participate in an event without becoming eligible for its reward. Apply a confirmed result at most once per local activity. |
| Arcade | Propose an Arcade activity from the shared drive, then return to the city with the same party. | Reuse the activity transition for a race. Preserve membership while the guest loads and restore each local return point on exit or failure. |
| Garage | A member can buy, upgrade or change vehicles while others continue driving. | Treat the garage as local presence and keep receiving room updates there. Keep city authority with a peer that is driving or transfer it before the current authority leaves the city. Restore the returning member's car and position, then send the current nearby actors. |

Prove membership and activity transitions over LAN before adding a public service. An optional rendezvous can advertise a
room or exchange reachable endpoints. A relay is a separate role for peers that cannot reach each other directly. Neither
role needs ownership of career saves or gameplay simulation.

Use a shared actor identifier and lifetime for each replicated vehicle or pedestrian. Keep rivals relevant throughout their
event. For city traffic and pedestrians, send updates for actors near each player and prioritize actors that may interact
with them. If the combined simulation and network budget requires fewer NPCs, reduce the shared population so players
still agree about the NPCs present. Validate spawn, movement, reactions and despawn on both peers while together and while
driving apart.
