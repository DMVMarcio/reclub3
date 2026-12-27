# Multiplayer

## System Link

The original game exposes **Networking > Xbox System Link**. The host chooses **Create Game**, a city and a mode. **Cruise**
is the free-drive entry point. Guests use **Join** and refresh the list if the room is still being created.

The runtime opens IPv4 UDP sockets. The two ports observed during startup are 1000 and 1001. Leave `join_ip` empty for local
discovery. Setting it to the host's IPv4 address or hostname also sends discovery packets directly to that address. A virtual
LAN can route those packets between PCs. Its adapter selection and the host's reply path still need a two-PC test.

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

To reproduce the loading stall with the default scripted timing, use
`b0 = "$cruiseHost menu+22:start menu+26:start menu+30:start"` and capture at 46 seconds. With `MC3_HURRY=0`, use
`b0 = "$cruiseHost menu+30:start"` and capture at 68 seconds. Both instances stopped
on the network loading screen on D3D11 with the default timing and on D3D12 with normal timing. The script log's
`the city` line fires during that transition, so verify the road and both cars visually before calling it a pass.
The single-player Arcade drive loaded San Diego on the same build with visible traffic and pedestrians. The network
tests used copies of the same profile. Repeat with distinct profiles and trace the start-to-drive transition on both
peers to find where it stops. Then verify remote car motion before testing NPC ownership and any career transitions.

## Persistent party design

Keep party identity and membership in the PC process, above the guest's System Link lobby. The party has a host, a member list
and an activity revision. It stays active as an individual player moves through the front end, pause menu, loading screen or
city. Treat each Cruise, race or Arcade launch as a new activity of that party.

| Activity | Player experience | Implementation checkpoint |
| --- | --- | --- |
| Open city | Members enter the same city from the menu or rejoin an ongoing drive. | Use System Link Cruise as the first shared city. Verify which cars, traffic, pedestrians and weather each peer already simulates. Give the host authority over shared NPC state if Cruise leaves it local or omits it. |
| Career events | Anyone can propose an event available in their own save. Every member confirms before the party leaves the city. | Attach votes to a particular proposal and membership revision. Cancel or ask again after a membership change. Check the original event prerequisites and reward eligibility locally for each save. |
| Progression | Players with more progress can help members in earlier events. Each player sees the events and rewards appropriate to their own save. | Share event IDs, joined status and results. Keep unlocks, money and rewards in each player's own game. A guest can participate in an event without becoming eligible for its reward. Apply a confirmed result at most once per local activity. |
| Arcade | Propose an Arcade activity from the shared drive, then return to the city with the same party. | Reuse the activity transition for a race. Preserve membership while the guest loads and restore each local return point on exit or failure. |

Prove membership and activity transitions over LAN before adding a public service. An optional rendezvous can advertise a
room or exchange reachable endpoints. A relay is a separate role for peers that cannot reach each other directly. Neither
role needs ownership of career saves or gameplay simulation.
