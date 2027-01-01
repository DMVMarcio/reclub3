# ReClub 3 Release Notes

Living changelog maintained continuously across chats and AI agents.

> **Rules for every agent & session:**
> - After every task that adds a feature, fixes a bug, or changes player-facing behavior, append a concise bullet under `## [Unreleased]` in the matching subsection (`Added`, `Changed`, `Fixed`, `Notes`).
> - Keep bullets short, clear, and player-facing (the launcher's auto-updater displays the first ~750 characters of the GitHub Release body).
> - Do **not** remove entries from `## [Unreleased]` until the version is tagged and published on GitHub Releases. At release time, rename `## [Unreleased]` to `## vX.Y.Z — YYYY-MM-DD`, insert a fresh empty `## [Unreleased]` above it, and follow [`.claude/knowledge/release-workflow.md`](../.claude/knowledge/release-workflow.md).
> - Never list internal-only refactors, unverified claims, or game assets.

---

## [Unreleased]

### Added

### Changed

### Fixed

### Notes

---

## v1.0.4 — 2027-01-01

**Highlights**
- Native Linux version (experimental), without Wine or Proton.
- Mods can do almost anything: 3D models from Blender and scripts in Lua.
- FSR 3, DLSS and frame generation with the Vulkan renderer too.
- Frame generation from 1.5X to 4X, and no more copy of the car behind it.
- No more dark flashes with FSR 3 or DLSS.

### Added

- **Linux version**, native, without Wine or Proton: the same launcher, effects, mods and multiplayer, drawn with Vulkan. It compiles the game's code on
  the first start, as on Windows. FSR 3, DLSS, frame generation and HDR (on Wayland) included.
- **Mods can now do almost anything**: 3D models from Blender in the city, with animations, lights, shadows and sounds, that cars crash into and drive on
  (ramps, bridges, whole tracks), and scripts in Lua for cars, people, weather, keys, camera and screen. They can't reach your files or the internet.
  Guide in `docs/MODDING.md`, with an example: a giant that hunts your car.
- **FSR 3, DLSS and frame generation with the Vulkan renderer too**, not only with Direct3D 12.
- Frame generation level to choose, for both methods: FSR 3 from 1.5X to 4X on any card with DirectX 12 or Vulkan, DLSS from 2X to what the card can do.

### Changed

- Vulkan is faster, about 15 to 20% more frames where the processor sets the pace.

### Fixed

- Walls, trains and streets seen from the side no longer flash dark for a moment with FSR 3 or DLSS on.
- No thin dark lines beside the small map.
- Low mist and light beams no longer darken the right and bottom edges of the picture.
- Frame generation no longer leaves pieces or the outline of the player's car on the road behind it, nor tears the reflections in puddles.

### Notes

- **The Linux version is experimental**: it has only run in a virtual machine that draws in software, FSR 3 and frame generation included, and never yet on
  a real graphics card nor on a Steam Deck. DLSS and HDR are in it but were never seen working there. Tell us in the issues how it runs on yours.

---

## v1.0.3 — 2027-01-01

**Highlights**
- Much lighter on every PC, and frame generation on any DirectX 12 card (DLSS on RTX 40 and 50).
- Real water, streets and walls with depth, new trees, sun and moon shadows, passing showers.
- PlayStation 2 mods work: cars, parts, menus, texts and engine sounds.
- Multiplayer: career together from a new save, same rivals for everybody, traffic you can hit.
- Lights flicker much less with ray tracing, which now also runs on Vulkan.
- Free camera that stays yours, and a mouse that picks the right profile.
- HDR settings, volumes, and every option in the F10 panel, in six languages.
- Crashes and freezes fixed.

**Everybody in a multiplayer room needs this version.**

### Added
- **Frame Generation** (AMD FSR 3) on **any DirectX 12 graphics card**, the RTX 20 and 30 series, AMD and Intel included: a computed frame between every two of the game, about twice the frames on the screen. **Automatic** only works while the game cannot keep up with the monitor, **Always** at all times. Off by default, in Graphics; F9 shows both rates.
- **DLSS Frame Generation** on the **RTX 40 and 50 series**: NVIDIA's own, with less delay, and up to 6X on the RTX 50. The launcher downloads it (6 MB, from NVIDIA) together with DLSS. Generation Method, in Graphics, goes back to FSR 3.
- **Cars from PlayStation 2 mods**: whole cars (`.pck`, with their `_g` and `_o`) become the Xbox's as the mod is installed, with their body, parts, textures and materials, brand new ones included. Packs may bring the game up to 254 cars; the console had room for 127.
- **Rims, tires, exhausts, brakes, decals and plates from PlayStation 2 mods**: the parts that all vehicles share become the Xbox's too, changed ones and new ones, and are added to the game's own.
- **Menus from PlayStation 2 mods**: logos, car and brand pictures, loading screens and whole menus (`flash/*.pck`) become the Xbox's, as do loose textures (`texture/*.tex`). What a mod repeats of the original game is left out, so sharp letters and icons stay. Menus may list more than 128 cars.
- **Texts from PlayStation 2 mods**: names of cars, parts and races, in all the game's languages, are joined to the Xbox version's own texts, from as many mods as are on.
- **Engine sounds from PlayStation 2 mods**: a mod's engine (`audio/banks/e_*.bnk` with its `.td`) becomes the Xbox's, changed ones and new ones. The launcher now tells which files of a mod only work on the PlayStation 2.
- A small window tells how far the conversion of a big mod is, when it is done as the port starts.
- **Sun and Moon Shadows** on every graphics card: cars, people, trees, lamp posts and road signs throw their own shadow on the street, leaves included, without ray tracing. On by default, except in the Original profile.
- **Smoke Shadows**: tyre smoke, dust and steam dim the light of the sun, the moon, street lamps and headlights behind them and darken inside, with or without ray tracing. On by default, except in the Original profile.
- **City on Cars** on every graphics card: paint, windows and chrome reflect the street around the car, with its lit fronts, signs and sky, instead of the grey picture of the console, without ray tracing. On by default, except in the Original profile.
- **DLSS Notice**: on a graphics card that runs DLSS and does not have it yet, the launcher says so once and offers the download. Whoever plays with FSR 3 changes to DLSS by itself once it is there.
- **Ray tracing on Vulkan**: shadows, occlusion, reflections in the road and on cars, and bounced light, as on DirectX 12.
- **Living Signs**: the neon and light boxes of shops shine and light the street in their own colour. A few blink, stutter or have dead tubes, always the same ones. On by default, except in the Original profile.
- **Details of cars**, each with a switch, on by default except in the Original profile: **Glowing Brakes** after hard braking, **Exhaust Heat** that shakes the air behind the pipes, **Dirt on Cars** that gathers as they drive until rain washes it or the game makes the car whole again, as in the garage and at the start of a race, and **Tyre Marks** that stay on the street for a minute or two.
- **Passing Showers**: rain stops and comes back, and showers pass on cloudy nights. Streets get wet drop by drop and dry in patches, and cars, clouds, lightning and the sound of rain follow. Everybody in a room sees the same shower. On by default, except in the Original profile.
- **Worn Asphalt**: streets with cracks, patches, oil, old tire marks and faded lines that differ from place to place, instead of one clean picture repeated. On by default, except in the Original profile.
- **Real Depth**: joints, cracks, bricks, tiles and window recesses near the camera have a depth of their own, hide what lies behind them and throw shadows. Old streets have potholes, which fill with water in rain. With its own strength, on in the Complete and Ultra profiles, and next to nothing for the graphics card.
- **Realistic Water**: the sea and canals of San Diego, Detroit and Tokyo have waves that move and never repeat, waves that run up the beach and back as smoothly as the game itself, with foam that opens into lace and sand left wet behind them, a horizon that fades into the sky, a path of light under the sun and moon, and the city, sky and lamps reflected in them, with or without ray tracing. On in the Balanced, Complete and Ultra profiles.
- **Volume sliders** in the launcher and in F10 > Sound: everything, effects, voices, music and the player's car.
- **Close the Game**, at the end of the game's Options and in the F10 panel. It asks first.
- **Garage Limits** (on by default): every car can take all rim sizes, tire widths, tire profiles and ride heights the game has, and go down to 12 inches lower. Off, the garage offers what the original does.
- The **special move** (Zone, Agro, Roar) in the controls screen, for controller and keyboard.
- **Players in purple** on the small map and on the city's map in multiplayer, so that they are not mistaken for rivals (Multiplayer > Players in Purple).
- The **F10 panel** has every option of the launcher, with the same look, help texts and six languages, and separate Multiplayer and Tools pages.
- **Rivals Match** (Multiplayer page): in a room's races, career or not, rivals get cars about as fast as those of the players. By the average of all cars, by the slowest one, or by the host's as in the original.
- **HDR adjustments**: the screen's peak brightness, the white level and how strong the highlights are (Graphics > Screen, with HDR on).
- Mods and saves can be installed from a **.zip or a folder**, also by dropping it on the launcher, which shows what each mod holds, in the six languages.

### Changed
- **Lighter on every PC**, with nothing taken from the picture: the game's glow costs the graphics card 18 times less, trees are no longer sent to it again in every frame, and the processor does less for textures and keys. On the machine it was measured on, the Original and Light profiles took almost half less of the graphics card's time and Ultra in the rain went from about 120 to 150 fps.
- The **Original** profile now runs at 60 fps like the others. Who wants the console's 30 finds it in Graphics > Screen > Console Timing, which has to be turned on once more after this update.
- **Cars and people behind the camera** are now in ray traced reflections and shadows, and in the shadows of sun and moon: they no longer vanish as they leave the picture.
- **Trees**: made anew. In place of a few crossed flat pictures, trees and bushes of all four cities have round crowns with boughs and leaves that stay sharp from up close, lit as round shapes by the sun, the moon, lamps and headlights. Palms, hedges and bare winter trees keep the game's own shapes.
- The room, the career together and the traffic were largely rewritten. The panel tells why a race cannot be started yet.
- The **F9 profiler** now measures instead of guessing: how many milliseconds a frame each part takes in the game, in its drawing and on the graphics card, and how many puffs of smoke, lights, cars and objects there are, now and at most. The log keeps the figures while it is open.
- **Trees** near the camera took 4 to 7 ms of the processor in each frame. They take about 1 ms or less with the same look.
- The update window, the first build of the game, the wheels' camber and spacing and the profiler are in all **six languages**.
- Pedestrians are no longer claimed to be shared: each player sees their own.

### Fixed
- **Shadows of buildings that came and went**: about one in ten blocks of a city (628 in San Diego) was unknown to the shadows, so they had none, or only while the building was in the picture, as on the square of San Diego. The same places also lacked 3D grass and shelter from the rain.
- **Freezes as the menu appears and in the first seconds of driving**: the shaders of DirectX 12 and 11 were compiled anew at every start. They are now kept between runs, the port's own come ready in the package, and textures arrive without stopping the picture.
- **DLSS and FSR 3** no longer pull a faint trail behind people, rain, spray, sparks and smoke. Motion Blur follows people too, limb by limb.
- **Crash in the career, also when playing alone**, some time after two tournaments were open at once: a list was read past its end.
- **Crash of the guest** when somebody went back to the menus during multiplayer.
- **Races that only the guest's career has** now show for everybody, on the map, in the city and in F10, and either player can propose them.
- **Traffic in multiplayer** could be driven through, pushed without a crash, and flickered. A car that is hit is now thrown on the spot, for all players.
- **Rivals lost on the guest's side**, driving into walls or left standing: they always follow the host's. Everybody has the same number of them in the same places at the start.
- **"1st" on the screen** without having come first: in multiplayer the rivals that had finished were not counted.
- **Hydraulics and air suspension took the free camera to the car's side** and held it there, also just by standing still while the car sank. With the free camera on, it stays where the player puts it.
- **The mouse picked the wrong profile** in the list of saves: the pointer had to be above the one you wanted. The pointer now picks the row it is on, there and in every other menu.
- **Jumps, driving on two wheels and wheelies took the free camera** to a fixed view until the car was down again. It now keeps following the mouse and the right stick. **Stunt Cameras**, under Lens and Camera, brings the game's own views back.
- **Trees lost their leaves** a short way off. Crowns stay full to the end of the view.
- **Jagged edges in the race's display**: the bars at the left and right, the small map's ring and the speedometer's rim are drawn smooth.
- The **red bar of damage** around the speedometer ran crooked across its rim, as on the console. With the sharp display it follows the rim, and the needle points exactly at the marks.
- **Crash in multiplayer** when the traffic of the city changed hands, as on the way back from a race.
- **Career together from a new save**: after the first car was bought, the first rivals and races did not show for the guest.
- All rivals of a multiplayer race drove the **same car**. Everybody now sees the same varied ones.
- **Rivals, players and traffic jumped** now and then on the other computers. They glide over lost and late packets.
- **Rivals in the city** were each player's own, so one saw Vanessa where another saw somebody else or nobody. Everybody now has the same ones, those whom any player of the room has met, also when they come out while driving about.
- A challenged rival **leads the way or waits at the race** as in the original, and the room is only asked at the start. The race is his own, with him in it, and the room stays in the career for the rest of his series, also with Restart and Next Race.
- **Capture the Flag** had no opponents in multiplayer.
- **Neon under the car** no longer colours the tyres' smoke, which flashed with the pulse.
- **Camber and spacing** of the wheels were undone when confirmed or on leaving the garage. The Spacing entry has its icon.
- The launcher **crashed when a controller's button was changed** in it.
- **Crash on the way from the city to the garage** with ray tracing on.
- **Mods now really replace the game's files.** Until now they were listed, but the game went on reading its own.
- **Car parts from the PlayStation 2 version** came out twice as large and with torn surfaces. They now match the Xbox's.
- A .zip of a mod or of saves can no longer write outside its own folder, and saves of other games in it are left out.
- Saves and packs that are deleted or replaced go to the **Recycle Bin** instead of being lost.
- **Lights flickering with ray tracing**: bounced light is now gathered over several frames, so its blotches crawl far less over walls and the road, and the light of sparks and flames no longer comes and goes through the car's body.
- With **ray traced shadows**, lamps that shine all around (wall lamps, signs, lights on the water) gave no light at all.
- The **neon under cars** hardly showed: each tube now lights the road, the skirts and the wheels, on lowered cars and with ray traced shadows too.
- Career races in multiplayer had **no rivals**.
- Whoever won a career race in multiplayer got **no money and no unlocks**. Now everybody whose save has the race open gets the first prize, once.
- Shared traffic was missing when the city was led by a player other than the game's host.
- Street garages did not open in multiplayer.
- The game announced "Host is restarting race" when the room went to a race.
- Leaving the room created it again, and the panel stayed open over loading screens.

### Notes
- All players need this version: the room does not accept older ones.
- A mod with races of its own needs a new profile: the game calls older ones damaged while it is on. They are left as they are and work again without the mod.

---

## v1.0.2 — 2026-12-29

### Added
- **Synchronized multiplayer race start barrier** (`MCP4` TCP_NODELAY + RTT compensation): every player pauses automatically while anyone is loading or fading in, then unfreezes together into the full **race intro cutscene**, **3-2-1 countdown**, and **GO!**
- **Complete Co-op Career mode**: selecting Career in System Link now instantiates genuine `CareerCruiseMode` with street race beacons, tournaments, roaming Hookmen rivals, native 3D player nameplates above remote cars, full guest HUD and Large Map (`Back` / `NAV SYSTEM`), strict mutual Co-op per-save eligibility (advanced players can browse and launch a less-progressed teammate's unlocked events from `F10 -> Party`, while locked late-game events are blocked with a toast), Career-only owned garage vehicle selection (with an automatic Class D starter loaner for brand-new 0-car saves and automatic native Career progression unlocking once the 1st car is purchased at the Garage), live Garage vehicle visual sync across peers (`VehicleUpdate`), synchronized race/tournament launches, and native Team Victory rewards (real cash, cars, and unlocks credited per save).
- **Return to Career Cruise from races**: hosts in Co-op Career races now get a native **Return to Career Cruise / Voltar a Carreira Livre** option in the in-game **Pause Menu**, **Post-Race Menu**, and **`F10 -> Party`** to bring every player directly back into shared Career Free Roam without returning to the Lobby.
- **Authoritative 1:1 synchronized multiplayer traffic (`MCT2`)**: host streams every visible traffic car across all 48+ `TrafficMgr` slots at 30 Hz over multi-chunk UDP (`MCT2`, <= 1026 bytes per chunk, zero truncation, exact render-list visibility check), while guests spawn exact matching vehicle models/colors natively with deterministic slot parity and drive them via host-clock alignment, adaptive jitter buffering, cubic Hermite splines, and quaternion Slerp across both Co-op Career/Cruise and multiplayer races.

### Changed
- Upgraded the Party protocol to `MCP4` with `TCP_NODELAY`, immediate dirty-triggered flushes, live per-member RTT ping display in the Party overlay, replicated per-player Garage vehicle configs (`VehicleUpdate`) and active Career event lists (`SyncCareerEvent`), and faster guest UDP heartbeats (`250 ms`).

### Fixed
- Hardened city render-pass pointer traversal (`city_parts`, `city_blocks`, `race_cars`, `scene`) against unaligned or out-of-range guest pointers (preventing `guest 00000001` crashes on imported or unexpected save states) and added diagnostic logging for invalid pointers and city render transitions.
- Launcher no longer shows the **Compile / Compilar** button when the game DLL is already up to date (`DllNeedsBuildQuick` now inspects actual `kGame.images` build outputs instead of looking for `"ReClub 3.dll"` with a space).
- Fixed a GPU render-target read-back heap overflow (`D3D_BlockOnResource` -> `Sync` in D3D11/D3D12/Vulkan) that could crash on city reload when a former render-target address was reused by a smaller or compressed texture.
- Fixed a multiplayer race start-barrier race condition where clearing the barrier immediately on host release could overwrite `BarrierGo` on a guest during a slow frame and leave the guest stuck on the "Waiting for players" banner until timeout.
- Street garage doorway entry in Co-op Career now opens at 30 m, initializes `GarageEntry` bidirectional crossing (`+0x50 = 0`) and `Career::IsCityUnlocked` during network loads, and reliably enters the Garage the moment the car physically crosses the open doorway line into the bay without triggering outside on the street.
- Closed remaining solo Co-op Career race launch bypasses (`CareerMgr::PrepRace` from Map/Series menus, `CareerMgr::Transition`, Hookman Follow-Me triggers, and live player-count validation) so hosts can never launch a race solo when a guest lacks access or synced progression.
- Clicking **Networking / Rede** on the Main Menu (or pressing **Back** to return) now plays **one** single building camera transition straight to Host/Join (`0x14 <-> 0x20`) instead of repeating the animation 2–3 times through the hidden Xbox Live selector (`0x1E`), while preserving the native Lobby Flash zone (`OKforLobby`).
- Street garage interior entry triggers (`sub_001E2DA0` / `sub_00364FB0`) now instantiate reliably in Co-op Career across all four cities (fixing `AllowMultiplayerGarageDoors` returning false while `LoadRace` temporarily cleared `isNetworkGame`), filter line-crossing checks strictly to the local player so remote peers never consume or trip your trigger, and restore the returning car outside on the street using the pre-entry approach position.
- Street garages in multiplayer no longer teleport players inside from the sidewalk (`dist < 9.5 m`); players must now physically drive inside the open garage bay to trigger MC3's native interior trigger (`sub_001E2F70`), and a remote player entering a garage can no longer pull other players in (`sub_001E2D60` local-player guard).
- Exiting the Garage after buying, swapping, or customizing a car now broadcasts the updated `0x108`-byte vehicle config over `MCP4` and seamlessly reloads remote peers' open city (~1.8 s, keeping System Link connected and restoring street position) so everyone sees the new car visually in 3D.
- Hooked all remaining in-world Co-op Career launch paths (`sub_001D65C0` street race beacons, `sub_001D6680` tournaments/clubs, `sub_001D1550` roaming Hookmen, and `sub_00277990` safety gate) and tightened `CheckPartyCareerEligibility` so a host can never launch a locked Career race solo while guests stay stuck watching in free roam.
- Brand-new 0-car saves now evaluate native MC3 Career trigger scripts (`0x27C110` / `0x279210` / `0x279370`) on Garage exit and Co-op Career entry so initial San Diego rivals and races unlock immediately after purchasing the first car.
- Fixed a host party-loop queue bug (`party.cpp`) where remote peer commands could echo back as a host command on the following poll tick.
- AI rival bots in multiplayer races now spawn and race cleanly on both host and guests with deterministic vehicle configs, full HUD position totals (`POS X/N` including bots), and 40 Hz authoritative physics sync.
- Non-Career multiplayer modes (Circuit, Ordered, Unordered, CTF, Paint, Tag) are now strictly isolated as Arcade and never award Career money or modify Career saves.
- Guests in Co-op Career no longer crash (`sub_0001D190`), hang on a 45-second loading screen, disconnect from System Link/Party (`sub_001AD9D0` state barrier timeout), or spawn with a frozen car (`[sim + 0x15C]` hold lock) when exiting the Garage back into the shared city.
- Toast notification banners (`party_panel.cpp`) now word-wrap long messages and dynamically scale long titles so text never overflows outside the box.
- Guests in Co-op Career no longer crash in `MapUI::Update` (`0xB2D80` / `0x2CAAD0` reading remote player 0's NULL input device), now see their own Career missions/tournaments/street beacons on both the minimap and Large Map (`Back`), and see native 3D player nameplates above every player's car.
- Guests in Co-op Career no longer spawn with a hidden HUD or fail to open the Large Map (`Back`) when `local_slot != 0`, and no longer crash in single-player Career AI difficulty tuning (`0x1E42D0`).
- Infinite black screen when returning to the menu from Career free roam (`FATAL: Heap overrun` while reloading `mcstrings_x.strtbl` into the retail 47 MB main heap; expanded to 64 MB within the 128 MB PC RAM pool).
- Multiplayer "Return to Lobby" double-triggered `sub_0018C1B0` on the host (and showed the guest toast to the host), and could bounce guests entering the city on a stale `lobby_seq`.

### Notes
- Host and guests must run the same build (`v1.0.2` or newer) because the Party control channel uses the `MCP4` protocol on TCP `31030` and `MCB1`/`MCT2`/`MCV1` on UDP `31031`.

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
