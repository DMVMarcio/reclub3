# Midnight Club 3: DUB Edition Remix – Native PC Port

Unofficial Windows port of the original Xbox version, made by static recompilation with
[Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp): the game's code becomes C++ and runs natively on x64.
No game files are part of the project; it uses those of your own copy, in the `assets` folder.

- What works and what has not been verified: [docs/STATUS.md](docs/STATUS.md)
- Planned improvements and where each one starts: [docs/ROADMAP.md](docs/ROADMAP.md)
- Technical knowledge and rules for AI assistants: [CLAUDE.md](CLAUDE.md), [.claude/knowledge.md](.claude/knowledge.md)

## Playing

Run `out\build\release\MC3.exe`. A **launcher** opens first, in the languages of the game: choose a profile, from **Original**,
the console's picture and pace, to **Ultra**, with ray tracing, or set every option by hand, each with what it does and how much it asks of
the graphics card. It suggests a profile for yours, takes it on the first start, and keeps your own settings while you try others. **New Profile** makes one of your own,
shown before the others: name and colour it, and what you change while it is selected stays in it. It also has the controls, says whether the game was found in `assets`, and downloads NVIDIA's DLSS on cards that run it. The mouse, the keyboard and the
controller all work there: Page Up and Page Down, or the shoulder buttons, change the page, and Start plays. **Launcher**, on the System
page and in PC Options > General, turns it off; then hold Shift as the game starts to see it, or start with `--play` to skip it once.

The port's settings (display, resolution, renderer, MSAA, frame rate) are in the game's **Options > PC Options**, and in a panel on **F10**.
The **F10 > Party** tab keeps a room roster across menus, driving and the garage. Use **Networking > Xbox System Link**
for the shared drive. See the [multiplayer guide](docs/MULTIPLAYER.md) for setup and current coverage.
Xbox, PlayStation and Switch controllers are supported through SDL3, and so are generic ones, also those whose D-pad is a hat. One the port
does not know starts working at its first button press with a guess of what is where; if something is swapped, **Set Up Controller**, on the
launcher's Controls page, asks for each button in turn and remembers that model.

**F11** or Alt+Enter switches between the window and the full screen, in the game and in the launcher. **F9** shows the frame rate over the game, a
second press adds the details (frame times, resolution, upscaling, graphics card, memory), and a third hides it. **F8** shows the game as the
console drew it, in the console's resolution and with none of the port's improvements, and a second press goes back to your settings. The
frame rate stays as you have it, and nothing of this is saved.

The **mouse** works in the game's own menus, on the buildings, in the pause menu and in the garage: point to select, click to choose, the right
button goes back and the wheel moves the selection. On a value, the left half steps it back and the right half forward. In the garage, click the
pictures at the top or turn the wheel. On the city's map, point at a race, a rival or the garage to see what it is and click to
set it as the destination; the wheel, or a click on the words at the top, changes the city.
**Mouse in Menus** in PC Options > General turns it off.

To change the controls, open **Options > PC Options > Controls**, or the game's own controller screen, which now leads to the same
place. The row at the top switches between the controller and the keyboard and mouse. Choose a box with A or a click, then press the
new button, key or mouse button; Esc cancels. If another control had it, the two trade. X restores the defaults, and Y opens the
game's original list of ready-made layouts. The bindings are in `[controller]` and `[keyboard]` of `settings.toml`, beside the exe.

Default keyboard:

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| W / S | accelerate / brake | Arrows | D-pad |
| A / D | steer | Enter or Esc | Start |
| Space | A | Tab | Back |
| Ctrl | B (weight transfer) | C / E | black (camera) / white (headlights, enter an event) |
| Shift / Q | X (nitro) / Y (look back) | F / R | L3 / R3 |
| I J K L | right stick | Num 8 / Num 2 | left stick up / down |

In the game's menus some keys do what they do in other programs, whatever they are bound to: **Enter** chooses, **Esc** goes back (and
closes the pause menu), **W A S D** work as the arrows, and Page Up / Page Down are the triggers, F1 is Start. Menus take every press at once,
also while the list still moves, and the mouse goes straight to what it points at; **Quick Menus** in PC Options > General brings the
console's pace back.

The game's prompts show the keys while you play with the keyboard, and the buttons again as soon as you touch the controller:
those of a PlayStation controller when that is the first one. **Button Icons** in PC Options > General chooses by hand, and **Sharp Button Icons**
brings back the console's own small pictures.
The game's texts are redrawn at your resolution, in their own shapes; **HD Text** in PC Options > General brings back the console's.
So are the pictures of the menus and the map: icons, frames, the logo, the brands and the loading screens' photographs. **HD Menu Images**
in PC Options > Graphics brings back the console's, for all of them or for the photographs alone. A picture of your own texture pack always
comes before ours.

The launcher's **Add-ons** tab installs **texture packs**: choose a `.zip` or a folder, or drop it on the window. Turn each on or off and
order them with the arrows; of two packs with the same texture, the higher one is used. A folder can be used from where it is, on any drive,
without a copy, or copied to `addons\textures`. Under **Folders** you can add folders of your own, on other drives too: what is in the
`textures` and `music` folders inside each one shows up by itself, and you choose which folder new add-ons go to.
**Packs made for PCSX2** work as they are, `.zip` or folder. Of the PS2 version's pictures, those the Xbox version also has are used:
about 4900 textures of the city, the cars and the menus. The buttons stay the Xbox ones.
To make one, turn on texture dumping in the F10 panel: the textures you see are written to `textures\dumps`. Keep the file names, save as PNG or
DDS (BC7 looks best), and add a `pack.toml` (`name`, `author`, `version`, `description`) and a `cover.png` if you like.

Under **Music** you add **songs of your own**: MP3, OGG (Vorbis), WAV and FLAC files or whole folders, chosen or dropped on the window. A folder can
be used from where it is, or copied to `addons\music`. In the game each folder is a choice of its own in Options > Audio > Music, beside the game's
kinds of music, and the title and the artist show as for the game's songs. With **Mix with the game's songs** they also play when Music is set to All.
Turn off a whole folder, or single songs, in the launcher.

The right stick, its keys (I J K L) or the mouse turn the **camera** around the car. Standing, it stays where you leave it; driving, it goes
back behind the car as soon as you let go, or once the mouse is still for a moment. The mouse pointer hides while you drive and is back in
the pause menu. It goes down to the road, and comes closer to the car where the road is in the way.
PC Options > Lens and Camera has it all: on or off, the mouse, the speed, and up and down swapped.
On a screen that asks for a text (a name, a code) just type: Enter accepts, Esc leaves. **Keyboard Typing** in PC Options > General turns it off.
A steering key turns the wheel little by little; **Key Steering** in PC Options > General makes it turn all the way at once.

The game runs at 60 frames per second. **Max FPS** in PC Options > Video Settings (MAX FRAME RATE in the F10 panel) changes it: 30 as on the console, the monitor's refresh
rate, or more. **Console Timing**, there too, restores the console's exact timing, with menus at half speed.

On a wide screen (21:9, up to 32:9) the game shows more of the city at the sides; loading screens and movies stay 16:9.
**Ultrawide** in PC Options > Video Settings turns it off at the next start. **Fill Window**, there too, lets the game take the whole
window, without black bars, and follow it as you resize it: the city and the race's display keep their proportions, and menus are stretched a
little. Off, the picture keeps its shape between bars. Loading screens and movies always do.

PC Options > **Race Display** is about what is drawn over a race. **Speed Unit** chooses mph or km/h. **Keep Shape** never stretches it, and
**Sharp Display** draws it finely at high resolutions. **Display Size** and **Display Margin** set how large it is and how far from the sides;
**Gauges** and **Time and Position** hide parts of it. **Map Aligned** puts the map's streets where the city has them: on the console
they are a few metres beside, so that your car seems to be off the road. **Notice at Edge** puts the blue notice of a race against the
side of the picture; off, it floats where a television's border would have hidden its end, as on the console.

PC Options > **Effects** turns each of the game's effects on or off at once: glow, light trails, light glows, sun glare,
road and car reflections, headlights, haze, smoke and sparks and traffic shadows; PC Options > **Lens and Camera** has the speed blur, and **Weather and Nature** the rain.

**Draw Distance** in PC Options > Graphics sets how far away street lamps, trees, signs and the traffic show, from 100%, as on the
console, to 400%. It starts at 200%. Above 100% the cars of the traffic keep their wheels as far as they show; the console leaves them out
from 75 m on.

**Ray tracing** (its own page) follows light through the city: shadows of headlights and street lamps, darker corners, and reflections in the
wet road and in cars of what is out of the picture too. It needs the Direct3D 12 renderer and a card made for it, starts off, and each
of its four rows can be set alone; without it, the effects above them do the same work for any card.

**Upscaling**, on the Graphics page, draws the city smaller and enlarges it, for graphics cards that cannot keep up. **FSR 1** works on any
card and renderer. **FSR 3** (any card) and **DLSS** (NVIDIA RTX) look better, as they gather several frames, which smooths edges too;
they need the Direct3D 12 renderer, and only what your computer can run is offered. **Upscaling Quality** goes from Native, which only
smooths, to Ultra Performance, a third of each side. The display and the menus stay at the full resolution.

PC Options > **Lighting** has what this port adds to lights and shadows. **Soft Car Shadow** puts a soft shadow under your car and your rivals' that follows kerbs and ramps and stays on
the ground in a jump. Off, they have the console's, a thin flat outline.

**Ambient Occlusion**, below it, darkens the corners of the city a little: the foot of walls, under awnings, doorways, kerbs.

**Sharp Reflections**, below that, puts buildings, signs, lights and cars in the wet road, strongly in rain and faintly in dry
weather. Off, the road has the console's streaks of light only. It needs **Road Reflections**, in the Effects page.

**Soft Car Reflections**, below that, takes the hard stripes that run over the paint and windows of moving cars out of what they
reflect. Off, they have the console's. It needs **Car Reflections**, in the Effects page.

**Dynamic Lights**, below that, makes headlights, tail lamps, street lamps and signs light the walls, cars, trees and road around
them. Off, only the player's headlights show, as a patch on the ground, as on the console.

**Headlight Shadows** makes cars, poles and railings stop the light of headlights, and **Street Lamp Shadows** that of the nearest
street lamps. Both need **Dynamic Lights**.

**Distance Fog**, on that page too, makes the city fade with the distance, near the ground more than up high, faintly on a clear night
and strongly in rain. Off, there is only the console's, which is hardly seen.

**Light Beams** shows the light of street lamps and headlights in the air, faintly on a clear night and strongly in rain, and **Beam
Strength** sets how much. **Beam Shadows** makes cars, poles and trees cut the beams of the nearest ones; with **Ray Traced Shadows**, also
what is outside the picture.

PC Options > **Effects** has the console's own effects, and what the port draws in place of some. **Nitro and Neon Light** lets the flames of nitro,
sparks, neon under cars and the lamps of police cars light what is around them; the road and walls need **Dynamic Lights**. **Realistic Smoke** gives tyre smoke, dust and
the spray behind cars volume and curls, and the light of the lamps around, and lets wheels that spin or slide leave a trail that stays for a few seconds.

PC Options > **Lens and Camera**: **Motion Blur** blurs the city, each car and each turning wheel along its own way, as a film camera does, and your car
stays sharp; **Blur Strength** sets how much, and off, the console's **Speed Blur** at the edges is back. **Replay Focus** keeps the car sharp in
replays and softens what is before and behind it. **Lens Drops** puts drops of rain on the camera.

PC Options > **Weather and Nature**: in rain, **Lit Rain** draws each drop on its own, lit by street lamps
and headlights, **Rain Splashes** shows where drops hit the ground and makes rings in the puddles, none of it under bridges and roofs, and **Wet Cars** puts drops on paint and
windows and water running down the sides. **Lightning** strikes now and then when it rains and lights clouds and street for a moment; turn it off
if flashing lights bother you. **Clouds** puts clouds with volume over the city, which drift with the wind and are lit by the moon and the streets, in
place of those painted on the sky, whose colours they keep. **Ground Mist** lays banks of mist by the water and in low streets, which take the light of
lamps and headlights. **Stars & Far Lights** puts stars between the clouds at midnight, shows the street lamps of the whole city from afar, which
on the console go out some streets away, and lights towns along the horizon. **Grass** grows tufts on lawns and verges near the
camera, which the wind and cars move. **Volumetric Foliage** fills out nearby tree crowns and palm fronds with layers of leaves
that catch the light at different angles. **Swaying Trees** adds wind movement to the city's tree props. Each option can be turned
off for the console appearance.

PC Options > **Surfaces and Street** is about what the city and its cars are made of, and what goes on in its streets. **Surface Relief** gives depth to bricks, joints and cracks, which lamps,
headlights and reflections follow. **Surface Detail** adds grain and stains finer than the game's textures, so that asphalt and walls are
not blurred up close. **Puddles** puts standing water on the road, a little on dry nights and much in rain; it needs **Road Reflections**
and **Sharp Reflections**, or their ray traced version. **Car Paint** puts a clear coat over the paint of cars and tells chrome, glass and
plastic apart. **Window Depth** sets shops and offices back from the glass, so that they move behind frames and posters as you drive
by, and reflects the street in the glass when seen from the side. **Fine Scratches** draws scratches and chipped paint sharp, more of them with each hit, and lets the light follow the dents; how much a car is damaged stays the same. **Broken Glass** gives broken windows sharp cracks that catch the light and a hole edged with shards. **Lights on Cars** makes street lamps, headlights and the lit city shine on them and run over the body as they move. In
the garage the two show its walls and its fluorescent tubes on your car. **Street Steam** rises from manholes and takes the colour of the lights around
it, and **Leaves and Litter** lie by the kerbs and under trees and fly up behind cars. **Pedestrian Count** goes up to twice the console's. With
**Pedestrian Falls** people whom a car hits are thrown by its force, fall, and get up once the way is clear; off, cars go through them, as on the console.

PC Options > **Light and Colour** sets the look of the city. **HDR Lighting** keeps the detail of paint and walls where strong lights meet;
off, it ends in white, as on the console. **Natural Glow** makes signs, lamps and headlights glow by how bright they are, in place of the
console's glow, and needs **Glow**, in the Effects page. **Sun and Moon** puts a sun in
the sky at dawn and dusk and a moon at midnight, **Sun & Moon Light** lights the streets, walls and cars that face them, with the shadows of
buildings across the city, and **Sun & Moon Beams** shows that light in the air. **God Rays** lets rays
of them down on the city through gaps in the clouds. Both stay where they are as the camera turns. With **Ray Traced Shadows** cars, trees and people cast
shadows in it too. **Colour Style** is Original, Natural, Vivid, Cinema or Neon. **Exposure** makes
the city brighter or darker. The garage and the menus keep the console's look, but for the light below.

**Bounced Light**, on the same page and in the garage too, lets neon signs, shop windows and lit walls colour the street, buildings and cars around them, and
**Bounce Strength** sets how much. **Ray Traced Light**, on the Ray Tracing page, finds that light in the whole city, not only in what the
screen shows.

The game's language is in PC Options > **General** and changes at the next start: English, Spanish, French, German,
Italian or Brazilian Portuguese, a translation of this port (voices, names and words painted in pictures stay in English).

## Building

Needs Visual Studio 2022 Build Tools (C++ and CMake) and clang 20, found in `archives\tools\llvm`.

```powershell
./dev.ps1
```

The first configure downloads AMD's FSR 3 and NVIDIA's DLSS from their publishers (see [THIRD_PARTY.md](THIRD_PARTY.md));
`-DMC3_WITH_FSR3=OFF` and `-DMC3_WITH_DLSS=OFF` leave them out. It generates the code in `generated/` and the exe in `out\build\release`. From scratch it took 265 s on a Ryzen 7 5700X3D;
after a change, about 20 s.

## Folders

| Folder | Contents |
| --- | --- |
| `assets/` | the game, extracted from the disc image (not in Git) |
| `config/game.toml` | addresses of the XDK functions, and hooks |
| `src/common/` | game information, archive reader, settings shared by the rest |
| `src/input/` | keyboard, mouse and controller bindings, what turns the camera, scripted input |
| `src/menu/` | PC Options and the controls screen: rows, texts, drawing |
| `src/launcher/` | the window before the game: profiles, options, controls, the download of DLSS |
| `src/game/` | replaced game functions |
| `src/upscale/` | FSR 1, FSR 3 and DLSS |
| `src/raytracing/` | the city as rays see it, and the shaders that follow them |
| `cmake/` | the download of FSR 3 and DLSS |
| `sdk/` | our copy of XBE Recomp with the patches listed in [docs/STATUS.md](docs/STATUS.md) |
| `tools/` | disassembler, archive reader, automated runs |
| `generated/`, `out/` | build outputs (not in Git) |

## Tools

- `tools/run.ps1 -Shots 10,30 -Capture 20`: runs, takes window pictures, and captures a frame (F3).
- `tools/scenarios.ps1`, `tools/renderers.ps1`: several scripted runs, or the three renderers, at once.
- `tools/sheet.py out.png folder...`: puts the pictures into one image.
- `tools/xdis.py dis|calls|refs|str`: disassembles and searches `default.xbe`.
- `tools/mem.py last 534770 4b2d48:12`: reads the game's memory from the last capture.
- `tools/dave.py list|extract`: lists and extracts the `assets_x.dat*` archives.
- `tools/pictures.py list|sheet`: names or lays out the menus' pictures, with the key each is known by.

Environment variables: `MC3_INPUT="12:start 14.5:a 20:right_trigger:5"` (second:control[:duration]), `XBE_PERF=5` (frame
times in the log every 5 s), `XBE_VERBOSE=1` (full log), `MC3_DEBUG=1` (the game's own debug messages),
`MC3_CLOCK=1` (game clock against the real one), `MC3_VOLUME=5` (sound at that percentage; the test scripts set it), `MC3_LAUNCHER=0` (no launcher) or
`MC3_LAUNCHER="2:600,300 5:play"` (clicks in it, second:x,y, then plays).
