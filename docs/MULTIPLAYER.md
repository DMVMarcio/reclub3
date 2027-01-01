# Multiplayer

Up to four players, on one network or on a virtual one (Radmin, Hamachi, ZeroTier). Everyone needs **the same version** of
ReClub 3: the room refuses another one and says so.

## Playing together

1. Everybody: **F10** (or **LB + RB** in a menu) > **Multiplayer**. One player creates the room, the others type that
   player's address and join. The room stays while each one drives, loads, or is in the garage.
2. The host goes to **Networking > Create Game**, picks a city and a mode, and starts. The others go to **Networking > Join**,
   or **Connect by IP**.
3. In the city, anyone proposes a race or another city in the panel. The others answer on the road: **LB + A** or **F1**
   accepts, **LB + B** or **F2** declines. It begins once everybody has accepted.

| Career together | What happens |
| --- | --- |
| Which races can start | Open in the save of one of the players, and open or already won in everybody else's |
| Rivals | The same ones for everybody, driven by the host's game. If that one is silent for more than 10 s, or its player leaves the race, each game drives them itself |
| Their cars | About as fast as those of the players: **Rivals Match** takes the average of all cars, the slowest one, or the host's as the original does |
| Rivals in the city | The same for everybody: those whom any player has met, three at most. Flash your lights at one and he leads the way or waits at his race; the room is asked at the start. Losing him, or a no, sets him free again |
| A race that a save does not have | It is lent by the one that has it while the room plays, and never saved. Those who help get no prize for it |
| Start | The race waits for the slowest computer, 26 s at most |
| Prize | Once anyone of the room comes first, every save that has the race open gets its first prize and what it unlocks |
| End | The host's pause menu, or **End the race** in the panel, takes everybody back to where they were in the city |

Races of the other modes are Arcade: they never change a career.

**Options** (Multiplayer page): Career Together, City Garages, Show New Cars, Players in Purple (on the maps), Rivals Match (how
fast the rivals' cars are, where the host's choice counts), Shared Traffic and its number of cars. With Shared Traffic, players
in the same city see the same cars, and a car hit by one of them is thrown for all. **Pedestrians are each player's own.**

### Networks

- The game talks over UDP 1000 and 1001, the room over TCP 31030 and UDP 31031, all through the host.
- On Linux, where only the administrator may open ports under 1024, the game uses UDP 31000 and 31001 instead. Both versions find each other.
- `join_ip` in `settings.toml` is the host's address, for networks that do not carry the game's own search. The panel sets
  it when joining a room.
- `bind_ip` is **this** computer's address on the network to use. Leave it empty unless the port picks the wrong one, which it
  shows in the panel.
- Playing over the Internet without a virtual network is not supported.
- `ReClub3.exe --party-host` and `ReClub3.exe --party-join=192.0.2.10` open or join a room at launch.

## Two copies on one computer

```powershell
. ./tools/paths.ps1
$env:MC3_HURRY = '0'; $env:XBE_VERBOSE = '1'
$s = @("renderer = 'd3d11'", "display_mode = 'windowed'", "pause_on_focus_loss = false", "fps_cap = 60", "launcher = false")
./tools/scenarios.ps1 -Instances @{ b0 = 1; m2 = 2 } -Party @{ b0 = 'host'; m2 = '127.0.0.1' } `
    -Inputs @{ b0 = "$cruiseHost menu+23:start"; m2 = "$cruiseGuest city+9:right_trigger:5" } `
    -Settings @{ b0 = $s + "bind_ip = '127.0.0.1'"; m2 = $s + "bind_ip = ''" } -Shots 47,52,57
```

Only the host binds the loopback address; a guest bound to it too never finds the game. `menu+23` leaves the guest time to
join: earlier, the host starts alone. The logs are `out/test/b0/logs/mc3.log` and `out/test/m2/logs/mc3-2.log`. Both copies
use the same save.

## How it is made

| Part | Files |
| --- | --- |
| Room: members, proposals, start barrier, results | `src/common/party.cpp` (TCP, protocol `MCP7`) |
| Which races can be started | `src/common/party_career.cpp` |
| Cars many times a second, and their smoothing | `src/common/party_npcs.cpp` (UDP), `src/common/net_motion.cpp` |
| The game's own session, and the room following it | `src/game/net_session.cpp`, `net_room.cpp` |
| Career's city, races and prizes | `src/game/net_career.cpp`, `net_activities.cpp` |
| Races and rivals that are open, and those lent by other saves | `src/game/net_events.cpp` |
| A rival who is challenged in the city, and the way to his race | `src/game/net_leads.cpp` |
| Rivals: their cars, and those who stand in the city | `src/game/net_rivals.cpp` |
| Movement of rivals and traffic, waiting for all | `src/game/net_cars.cpp`, `net_npcs.cpp`, `net_start.cpp` |
| Garages, coming back alone, new cars | `src/game/net_garage.cpp`, `net_reload.cpp`, `net_new_cars.cpp` |
| Game menus, maps | `src/game/net_menu.cpp`, `net_map.cpp`, `net_first_player.cpp` |
| Panel and notices | `src/menu/panel/` |

A race goes by its city and its place in that city's list (`party::RaceKey`). The numbers of the career's events differ from
save to save, so they never leave the computer.

What has been seen working, and what has not, is in [STATUS.md](STATUS.md).
