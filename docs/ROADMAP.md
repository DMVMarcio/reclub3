# Roadmap

Performance and fidelity to the original first, improvements after. Every improvement is **off by default or configurable**, so
that the original mode always exists. Techniques other ports already use are listed in
[reference-ports.md](../.claude/knowledge/reference-ports.md).

## 0. Fidelity (in progress)

What is missing is in [STATUS.md](STATUS.md).

## 1. Configurable Keyboard

- Done: keys, mouse buttons and the buttons of a real controller (`src/input/`), changed on the controls screen
  (`src/menu/controls_screen.cpp`) or in `settings.toml`.
- Done: a key turns the wheel little by little (`src/input/key_steering.h`; General > Key Steering, or `gradual_steering`, brings
  back the whole turn at once), and the game's prompts show keys while the keyboard is the device used last
  (`src/game/key_prompts.cpp`).
- Done: letters typed on the text screens (`src/input/typing.h`, `src/game/text_entry.cpp`; General > Keyboard Typing,
  `keyboard_typing`). Enter accepts, Esc leaves, and no key plays the game meanwhile.
- Done: controllers SDL does not know, set up step by step in the launcher (`src/input/pad_mapping.h`, `pad_setup.h`,
  `src/launcher/pad_setup_dialog.cpp`), kept by model in `[controllers]`.
- Done: the prompts name a PlayStation controller's buttons, and all of them are drawn anew, sharp (`src/input/pad_signs.h`,
  `src/menu/pad_button.h`, `src/game/button_pictures.cpp`; `button_signs`, `button_sharp`).
- Done: the letters of the game's texts and menus redrawn at the picture's resolution, in every language (`src/menu/fine_letters.h`,
  `src/game/font_pages.cpp`; `text_sharp`).
- Done: the pictures of the menus and the map redrawn the same way: 550 drawings (icons, frames, the logo, brands, maps, the count before a
  race) and 479 photographs (`src/menu/fine_pictures.h`, `src/game/menu_pictures.cpp`; `picture_sharp`, `picture_photos`). Left out: the
  small dark film behind the Arcade pages (`bg_arcade`, 224 frames of 64x64).
- Missing: steering with the mouse (left out for now by the user's choice), bindings for each controller of its own, the names of a
  Switch controller's buttons.

## 2. Settings Embedded in the Game

- Done: Options > PC Options, in the main menu and in the pause menu (`src/game/options_menu.cpp`), on a Video Options screen that
  the game carried but never offered. Video Settings, Graphics and General have the rows of the F10 panel (`sdk/runtime/app/panel.cpp`) and the
  language (`src/menu/options_rows.cpp`). The panel stays for texture dumping and as a way in when a menu is not at hand. Both change
  the same values.
- Controls opens the port's own screen. In the main menu it is on the building like the game's menus (`src/game/menu_wall.cpp`);
  in the pause menu, which has no wall, it is flat over the picture.
- Every text is in the game's five languages (`src/menu/menu_text.cpp`): a new row needs its words there.

## 3. 60+ FPS

- Done: `src/game/frame_rate.cpp`. The game's step is the real length of each frame, so MAX FRAME RATE (F10, `fps_cap`) sets the
  rate: 30, 60, the monitor's, or more. `console_timing = true` in `settings.toml` brings the console's timing back.
- Interpolation was planned and is not needed: the engine was built for 30 and 60 fps, and the car covers the same distance at 30,
  60, 75 and 120. The few values it counts in frames are scaled by hooks in `config/game.toml`.
- Replays are the race driven again from its buttons, so each frame gets the length it had (`src/game/replay.cpp`).
- Missing: long races, system link and police at high rates (see [STATUS.md](STATUS.md)).

## 4. Higher Resolutions and Ultrawide

- Done by the SDK: output and render resolution above the original, and the game's native 16:9.
- Done: true ultrawide, up to 32:9 (`src/game/wide_picture.cpp`). The game believes in a wider video mode, so it shows and culls more
  of the city at the sides and moves the race's display there; menus, the map and the garage keep the console's layout in the
  middle, with their bars and backgrounds drawn on to the sides; loading screens and movies stay 16:9. **Ultrawide** in PC Options >
  Video Settings (`ultrawide`) brings 16:9 with bars back, at the next start.
- Done: the blue notice of a race at the edge of the picture (`src/game/hud_notice.cpp`; **Notice at Edge**, `notice_at_edge`).
- Done: the picture takes the whole window and follows it as it is resized (`src/game/fill_window.cpp`; **Fill Window**,
  `fill_window`). The view to the sides follows the shape, and so does the race's display; menus are stretched, by a quarter at most, then bars.
- Missing: menus laid out for a window resized later; the effect targets keep the console's fixed sizes (for
  example 360x240).

## 5. Custom Textures

- Done: dumping and replacement as PNG/DDS (`textures\dumps`, `textures\replacement`), also while the game runs; packs installed from the
  launcher's Add-ons tab, in an order of the player's; large images kept in blocks and within half of the card's memory.
- Done: packs made for PCSX2, read as they are (`src/common/pcsx2_names.cpp`). Their names are hashes of the PS2 version's own data, the same in every
  pack; `tools/pcsx2_names.py` compares the pictures of one pack with every texture of the game and writes the table from their names to our keys.
  Of 6013 textures that are more than one flat colour, 4900 have a picture.
- Done: packs used from where they are, and folders of add-ons on other drives (`src/common/addon_folders.cpp`).
- Missing: the cars' vinyls (`decal.xbpf`, `decal_g.xbpf`: 5394 pages of 8-bit pictures the game paints into the car's texture).
- Missing: readable names taken from the game's files.

## 6. Graphics

All configurable in real time, on top of `gpu/render_hooks.h`:

- Done: twelve of the game's own effects have a setting each, in PC Options > Effects, applied at once (`src/game/effects.cpp`).
  They are mapped in [game-internals.md](../.claude/knowledge/game-internals.md), section 7, which is where to improve them.
- Done: draw distance of the city's objects and of the traffic, 100 to 400% of the console's, in PC Options > Graphics
  (`src/game/draw_distance.cpp`).
- Done: people show up to about 250 m away, as far as the game keeps them, where the console leaves them out at 80 m: Pedestrian
  Distance in PC Options > Graphics (`src/game/draw_distance.cpp`). There are still at most 50 of them; raising
  that was not tried.
- Done: the race's cars keep their finer models 1.5 to 4 times farther, and are not left out at 110 m as on the console: Car
  Detail in PC Options > Graphics (`src/game/draw_distance.cpp`).
- Done: a soft shadow under the player's car and the rivals', in PC Options > Lighting (`src/game/car_shadow.cpp`). It reads the
  depth of the picture.
- Done: the glow of cars' lamps stays the size of the lamp far away, instead of growing as on the console: Sharp Car Lamps in PC
  Options > Lighting (`src/game/car_lamps.cpp`).
- Done: ambient occlusion of the city, in PC Options > Lighting (`src/game/ambient_occlusion.cpp`). Not on cars and people, which
  the game draws after it.
- Done: buildings, signs, lights and cars in the wet road, in PC Options > Lighting (`src/game/wet_road.cpp`), over the console's own
  streaks, by following rays over the picture.
- Done: lamps and headlights that light walls, cars and the road, in PC Options > Lighting (`src/game/city_lights.cpp`). On the
  console only the player's car (and the helicopter) lights the road; rivals and traffic have no more than the glow of their lamps.
- Done: shadows of headlights and of the nearest street lamps, a row each, by following the way to the lamp over the picture (same
  file). A street lamp's also darkens the light the game painted on the city.
- Done: fog by distance and height, in PC Options > Lighting (`src/game/distance_fog.cpp`), in the colour the game sets for each city,
  time and weather.
- Done: what cars reflect is softened, in PC Options > Lighting (`src/game/paint_map.cpp`), against the stripes that ran over them.
- Later: shadows of buildings and by the sun, light of lamps in the fog, depth of field, light trails.
- Done: FSR 1 on the three renderers, FSR 3.1 and DLSS on Direct3D 12 and Vulkan, in PC Options > Graphics (`src/game/scene_pass.cpp`,
  `src/upscale/`). Motion comes from the camera and the poses of cars, traffic and trains (`src/game/motion.cpp`).
- Later, for upscaling: movement of people and wheels, and a history for each player in split screen, which uses FSR 1 now.
- Done: ray tracing on Direct3D 12 and Vulkan with a card that has DXR 1.1 or ray queries, in PC Options > Ray Tracing: shadows, occlusion, reflections in the wet
  road and in cars (`src/game/ray_*.cpp`, `src/raytracing/`). Each stands in for the effect that every card can draw, which stays.
- Later, for ray tracing: shadows of signs' lamps, and light that bounces.
  It is one more level, with a setting of its own: the effects above stay as the choice of who has no card for it.

### The Look of Today

Agreed with the user: the focus for now, in this order, each step with settings of its own and the Original profile as the console.
With every effect on, what ages the picture is what they are laid on: grey and dim streets, lights cut off at white, flat surfaces.

1. **Light and colour** (done, `src/game/picture_look.cpp`): brightness kept above white, brought back to the screen by a curve; a natural glow of neon and lamps; contrast and
   colour styles. First, because it changes every scene and the next steps need it.
2. **Materials** (done, `src/game/materials.cpp`): relief of asphalt and walls, worked out from the game's own textures, and uneven puddles, which rain (6) fills.
3. **Car paint** (done, `src/game/car_paint.cpp`): clear coat, the lamps' light running over the body, metal and glass told apart.
4. **Light in the air** (done, `src/game/light_beams.cpp`): beams of street lamps and headlights, faint on clear nights and strong in rain.
5. **Light that bounces** (done, `src/game/bounced_light.cpp`): signs, shop windows and lit walls colour what is around them; ray traced at the
   top (`src/game/ray_bounce.cpp`), from the picture itself on every card.
6. **Rain** (done, `src/game/rain.cpp`, `puffs.cpp`, `tyre_smoke.cpp`, `car_paint.cpp`): drops lit one by one by lamps and headlights, splashes and rings on the
   ground, and drops and running water on paint and windows; smoke, dust and spray with volume, soft where they meet things and lit by the
   lamps around; and shadows in the beams of light (4), looked for on the picture on any card and by ray tracing at the top.
7. **Finish** (done, `src/game/motion_blur.cpp`, `depth_blur.cpp`, `lens_drops.cpp`): motion blur by object, wheels turning included; a blurred
   background in replays; drops on the lens. The game has no photo mode: a paused replay, with its cameras, is the nearest to one.

Left from step 7: motion blur knows what FSR 3 and DLSS know, so smoke and rain by themselves are not blurred, and a car in front leaves no
blur past its outline on what it uncovers but a guess.

Left from step 6: nothing but other smoke stands in the way of the light on smoke; the wind of a car does not push the water
on it; it rains into places with a roof, as on the console; the night of Detroit keeps its snow as it was.

Left from step 5: light bounces once, and without ray tracing a sign out of the picture lights nothing, so its light goes as it leaves the
view. A sign's light is judged by its colour on the screen, as the game does not tell what shines.

Left from step 4: the light close to the camera is left out, or driving within a beam would veil the whole picture.

Left from step 3: the cars that decorate the garage's shop keep the console's look; lamps shine through what stands between them and
a car; the lit city in the paint is made up, not the one around, which only the ray traced reflections show.

Left from step 2: the relief comes from the finished picture, so painted shadows count as height too. It only turns the light: joints, cracks and
bricks hide nothing behind them and stay flat seen from the side.

**Real depth** (done): looks are followed down into the city's pictures near the camera (`src/game/real_depth.cpp`), with potholes in old streets that fill with
water in rain. The outline of a wall stays straight, wheels do not sink in, and painted lines stay flat.

**Water** (done): our own waves, colour, foam and reflections over the game's sea, river and canals (`src/game/water.cpp`). Left: boats and piers leave no wake, and
cars that fall in make no waves.

Left from step 1: each draw of the game still ends at white, so that only
lights added over one another go past it.

Not solved by these: models of few polygons (mods) and blurred textures (texture packs).

### A City That Lives

Agreed with the user, after The Look of Today, in this order and by the same rules: a setting for each, and the Original profile as the console.

1. **Windows with depth** (first version, `src/game/window_rooms.cpp`; the user judges it before the rest, as a depth that looks false is worse
   than none): the game's own pictures stand back from the glass, shops by more than a metre and curtains and posters by a hand, and the glass
   reflects the street when seen from the side. A closed box with the picture on its walls was tried and left: it smeared the shops into streaks.
2. **A new sky** (done, `src/game/clouds.cpp`, `src/game/lightning.cpp`): clouds with volume that move, lit by the city and the moon, and lightning in rain that lights the street.
   Left as they are: the sky in the console's own pictures for wet roads and cars, and no thunder, as the game has no sound of one.
3. **Light of what happens** (done, `src/game/event_lights.cpp`): nitro, sparks, neon and the police's lamps light the road, walls, cars and smoke.
4. **Garage** (done, `src/game/car_paint.cpp`): the car paint of the streets there too, which reflects its walls and tubes.
5. **Sun, moon and the shadows of buildings** (done, `src/game/sun_moon.cpp`, `sky_light.cpp`, `city_shade.cpp`, `city_shape.cpp`): a sun at dawn and dusk
   and a moon at midnight that clouds cover, whose light falls on the city from where they stand, with the shadows of all its buildings and beams
   between them; with ray tracing cars, trees and people cast shadows too. Left as they are: the console paints its own light of the hour on the
   city, shadows or not, and ours comes on top; without ray tracing cars and trees cast none; the sky's pictures for wet roads and cars show no disc.
   Later: rays through the gaps between the clouds (`sun_rays.cpp`), which stand over the city wherever the camera looks, and stronger beams.
6. **Life in the street** (done, `src/game/steam.cpp`, `litter.cpp`, `trees.cpp`, `people.cpp`, all moved by the air of `street_air.cpp`): steam from
   manholes, leaves and paper that cars raise, tree props that sway, and up to 100 people. The game's limit comes from the number of people each stretch of pavement can hold.
7. **Details of cars** (done): brake discs glow after a hard stop and dirt gathers with the metres driven (`src/game/car_wear.cpp`), hot air
   shakes what is behind the exhausts (`src/game/hot_air.cpp`), and tyres leave rubber where they slide (`src/game/tyre_marks.cpp`). Only the
   race's cars have them, not traffic, and others in a room see the dirt their own game counts.

### A World of Today

Agreed with the user, by the same rules. Steps 4, 6 and 2 come first, in that order.

1. **Worn asphalt** (done): patches, cracks, oil stains, old tyre marks and faded lines, each in its place in the city (`src/game/worn_road.cpp`).
2. **Grass with volume** (done): tufts near the camera that move with the wind and with cars (`src/game/grass.cpp`, `src/game/grass_land.cpp`).
3. **Living signs** (done): neon and light boxes that shine and light the street, some that blink or fail (`src/game/live_signs.cpp`, the table
   of signs in `live_signs.inc`).
4. **Low mist** (done): banks of it near water and in low streets, lit by lamps and headlights (`src/game/low_mist.cpp`, `src/game/low_land.cpp`).
5. **Rain that comes and goes** (done): the street gets wet little by little and dries in patches (`src/game/weather.cpp`, the ground in
   `materials.cpp`). The sky and the light the city was loaded with stay. Not in Detroit, where it snows.
6. **Horizon and sky** (done): stars on clear nights and more lights in the distance (`src/game/night_sky.cpp`, `src/game/far_lamps.cpp`).

**Volumetric foliage** (done): the crowns of trees and bushes are made anew, with boughs and leaves, in the game's own draws. The
`effect_foliage` setting is independent of **Swaying Trees** (`src/game/foliage.cpp`, `src/game/tree_shape.cpp`). Lights see each crown as round (`src/game/crowns.cpp`).

### Open Points and Ideas

Noted with the user. The order agreed for what is left of the two lists above: **worn asphalt** and **rain that comes and goes**, **details of cars** and **living signs**. All done.

Limits of what exists, worth another look:
- Ray tracing: light bounces once.
- Without ray tracing: the city in the paint is only what the picture has shown, blurred and without cars.

Ideas, none of them looked into yet:
- **Photo mode**: a loose camera, focus and filters. The free camera and the blurred background of replays are a start.
- **Frame generation**: done with FSR 3 on any card, by Direct3D 12 or Vulkan, and with DLSS on the RTX 40 and 50 series, up to five pictures a
  frame. Missing: DLSS's with HDR output, whose picture its library would need in one of its own formats before ours is laid out.
- **Quality by the card**: the launcher finds the graphics card and proposes the options.
- Mods: the other sounds of the PS2 version. Memory of 128 MB, see 8. Steering with the mouse and the names of a Switch
  controller's buttons, see 1.

## 7. Multiplayer

- Done: a room of up to four players over the original System Link, the career's city and races together, shared traffic, street
  garages. See [Multiplayer](MULTIPLAYER.md), and [STATUS](STATUS.md) for what has been tested.
- Missing: tests between real computers, shared pedestrians, and play over the Internet without a virtual network (a
  meeting service, and a relay for those who cannot reach each other).

## 8. Mods

**Done**: loose files; cars, shared parts, menus, textures, texts and engines of the PS2 version; see [archives-and-mods.md](../.claude/knowledge/archives-and-mods.md). What was planned:

- The files are in the `assets_x.dat*` archives, "Dave" format (`tools/dave.py`, documented in
  [archives-and-mods.md](../.claude/knowledge/archives-and-mods.md)). A `mods/` folder enters at the game's own file
  layer: a loose file with the same path wins over the archive.
- This is also the base for `.hostfs` mods, which are loose files. Those made for the PS2 are converted; those for the
  PSP are not.
- Memory: idea for later, untested. The runtime gives the game the console's 64 MB (`kPhysicalSize` in
  `sdk/runtime/kernel/memory.h`); a development console had 128 MB. Twice as much would leave room for heavier models, more
  traffic and people, and more of the city at once. The game asks for a heap of about 47 MB as it starts, so that request must
  grow too. What the port itself adds (resolution, textures, menus) lives outside those 64 MB and needs none of this.
- Done: things of a mod's own, by scripts in Lua and models in glTF, see [MODDING.md](MODDING.md). Scripts are chosen over libraries (`.dll`) because these could do
  anything to a player's computer. Later: what scripts do shared in a party; traffic with a driver made by a script; a wider or narrower view in
  `camera.set`; the game's own search by balls (`0x2A7A30`, `0x2AAA60`), by which its cameras keep out of walls, finding mods' objects.
- Cars: tuning files are per vehicle and mostly readable (`tune/vehicle/`), models are `resources/vehicle/*.xbck`.

## Beyond the List: Race Display (HUD)

Asked for by the user. PC Options > Race Display has a row for each; off, the display is the console's.
- Done: never stretched, at any shape of the window, also as it is resized (`src/game/race_display.cpp`; `display_keep_shape`).
- Done: sharper. The gauges are drawn again for the size of the picture (`src/menu/gauge_art.cpp`, `src/game/gauges.cpp`), everything
  else is enlarged with a filter that keeps edges (`src/game/display_shader.cpp`; `display_sharp`).
- Done: speed in km/h, with the scale, the needle and the unit's name (`display_kmh`). The statistics of Xbox Live stay in miles.
- Done: size, distance from the sides, and the gauges and the time and position shown or not (`display_size`, `display_margin`,
  `display_gauges`, `display_race_info`).
- Done: the maps' pictures over the streets they show (`src/game/city_map.cpp`; `map_aligned`). The original draws them 7 to 15 m
  beside, so a car on the right of a street shows left of it.

## Beyond the List: Free Camera

Asked for by the user (`src/game/free_camera.cpp`, `src/input/look.cpp`; `free_camera`, `free_camera_mouse`, `free_camera_speed`,
`free_camera_invert`, `free_camera_stunts`). Off, and in the Original profile, the camera is the console's.
- Done: the right stick or the mouse turns the camera around the car. It stays while the car stands, comes back softly while it moves, and
  the player's hand always goes first. Walls shorten its way.
- Only the four cameras behind the car and the one of wheels spinning on the spot: inside it, in crashes, pursuits and replays the game's own
  stay, and where it goes to one gradually, the turn is undone on the way.

- Done: it goes down to the road, and closer to the car where the road is in the way.

## Beyond the List: People Who Fall, Damage, the Console's Picture

Asked for by the user.
- Done: people whom a car touches are thrown, fall and get up (`src/game/people_falls.cpp`, `src/game/ragdoll.cpp`; `people_falls`). Nobody dies.
- Done: sharp scratches in the car's own axes and light on the dents (`src/game/car_damage_hlsl.h`; `effect_car_damage`). How much a car is
  damaged stays the console's, as the user chose.
- Done: sharp cracks and shards in broken windows (`src/game/glass_damage_hlsl.h`; `effect_broken_glass`). The game breaks all windows of a car
  at once, and keeps where glass is missing in a picture that every car shares: one window at a time would need a change of its rules.
- Done: F8 shows the console's picture beside the player's (`src/launcher/comparison.cpp`).

## Beyond the List: Launcher

- Done: a window before the game (`src/launcher/`) with five profiles and the player's own, every option of PC Options with an explanation, a picture
  of what each option of the race's display does, the controls,
  the check of the player's copy, and the download of NVIDIA's DLSS library from its publisher, so that it is not redistributed.
- Done: the Add-ons tab, a section for each kind (`src/launcher/addons/page.cpp`), texture packs the first.
- Done: the music library (`src/common/music/`, `src/game/player_songs.cpp`, `src/game/radio.cpp`; `music_mixed`). The player's folders take the
  place of the console's own soundtracks, which the game already knew how to list and play.
- Next there: car mods.

## Beyond the List: Mouse in the Menus, Full Screen, Overlay

Asked for by the user.
- Done: the mouse in the game's own menus (`src/game/menu_mouse.cpp`, `src/input/pointer.cpp`; `menu_mouse`).
- Done: F11 and Alt+Enter (`src/common/full_screen.cpp`), and F9 for the overlay (`src/menu/overlay.cpp`; `overlay`).
- Done: the mouse on the city's map (`src/game/map_mouse.cpp`): its marks, questions, cities and tutorials.
- Frame generation shows there with both rates, the screen's and the game's.

## Beyond the List: Other Systems

Asked for by the user.
- Done: **Linux**, native ([linux-port.md](../.claude/knowledge/linux-port.md)). With FSR 3, DLSS, frame generation and HDR. Next: trials on real computers and the Steam Deck.
- **Android**, later: the same Vulkan renderer and SDL. Missing: the recompiled code for ARM, which the player would build on a computer, as a phone cannot be asked to
  compile it; controls by touch; textures in a format phones have; effects light enough.
- **iOS**: not promised. Code built by the player cannot be loaded into an app there without signing it again.
- **macOS**, in the backlog: Vulkan through MoltenVK, ARM, and the signature and notarization that Apple asks for.

## Beyond the List: Brazilian Portuguese

- Done: the sixth choice of the Language row, over the English game: menus, texts, subtitles and the port's own words
  (`src/common/portuguese.inc`, `src/game/translation.cpp`). `python tools/translation.py sheet` and `pack` edit it as a table.
- Next: the words painted in pictures (the map's NAV SYSTEM, the blue notice's PRESS, the garage's gauges), composed at start
  from the player's own copy.
