# Subsystem Deep Dive: Game Internals (guest side)

All addresses are guest virtual addresses of the USA `default.xbe` (SHA-1 `5bca1cf092edaadf876e8f80129900407a4a07b8`). Names are ours. The engine resembles Rockstar San Diego's RAGE predecessor. Add an entry only after confirming it in the disassembly or in a memory capture.

## 1. Frame Timing
The game advances a **fixed step per presented frame**, written to `0x4B2D58` for each screen: 1/60 s in menus, loading and movies, 1/30 s in play. It asks for two blanks (30 fps) everywhere but in movies, so on its own the menus run at half speed. `src/game/frame_rate.cpp` writes the real frame length into the step every frame; the 400+ readers of the delta follow it.

| Address | Meaning |
| :--- | :--- |
| `0x20B6F0` | Time manager update, once per frame |
| `0x4B2D74` | Measured delta |
| `0x4B2D70`, `0x4B2D48`, `0x4B2D4C` | Delta actually used |
| `0x4B2D50`, `0x4B2D54` | Frames per second |
| `0x4B2D58` | Fixed step, seconds |
| `0x4B2D5C`, `0x4B2D60` | Maximum (0.1) and minimum (0.0001) delta |
| `0x534770` | Mode, 1 = fixed step |
| `0x534774`–`0x534776` | Mode flags |
| `0x534768`, `0x53475C` | Frame count, elapsed time |
| `0x20880` | Applies a screen's frame mode, thiscall(object): `+0x4C` rate, `+0x48` divisor of it, `+0x54` substeps, `+0x58` 2 in play |
| `0x20BB00` / `0x20BAB0` | Fixed step from cdecl(rate, substeps) / measured delta; both only called by `0x20880`. The first is kept, to give the console's timing back when it is turned on in play |
| `0x9BE00` | thiscall(fps): frame times above which the city drops detail (`0xA0A60`, 17 and 20 ms at 60) |
| `0x4B13B0` | Frames per piece of tyre mark: 1 at 30 fps, 2 when `0x4B4E8C` is 1. Also tested at `0x12D946` and `0x355591`, for averages kept from frame to frame |
| `0x2D27C0` | Sets the presentation interval from an index 0–6, kept in `0x4B4E8C`; callers `0x29123`, `0x2918F`, `0x1B5894` |

**A replay is the race driven again** from the recorded buttons and random seed, so it only comes out the same with the same steps; every 30 frames the player's place is compared (`0x2DAC0`), and a difference ends it. On the console the step never varies; here `src/game/replay.cpp` keeps the length of each frame. Play state `[0x557ED0] + 4`: 2 race, 3 replay. Manager `[0x4CBAE0]`: recorder `+0xC` (its `+8` seed, `+0x10` frames since the last check, `+0x14` it came out different), `+0x38` the replay is over, set by `0x23C80`. `0x23DC0` begins recording, `0x23D50` the replay.

**Logic by the frame, scaled to its length** (hooks of `frame_rate.cpp`, unless Console Timing is on). The menus' camera, flying from wall to wall: seconds `0x50F160` of `0x50F168`, plus 0.033 at `0x15A799`; the animation's frame asked for at `0x15A880`, or a place between two by `0x220480`, thiscall(animation, out, seconds). The radio's fade, 0.033 at `0x1D21F`; its loop at `0x23B69` sleeps 30 ms and keeps it. A car's timer `+0x148`, `0x2CDAB0`.

**People** walk by their animation (`src/game/people_steps.cpp`): `0x22B150`, thiscall(player, out), goes on by `+0x10` frames an update from `+0xC` and gives the way between two whole frames, which `0x224EE0` adds to the person's place `+0x108`. Not one of them looks at the delta.

Flash movies keep their own rate: header `+0x28` is 8.8 fixed point (menus 15 fps), played by `0x64670` from the delta.

`[[p + 0x14] + 0x1C] + 0x34`, with `p = [[0x558814] + 8]`, is the player's car position (three floats): useful to compare physics.

The interval written is `0x80000002` (two blanks, or at once when late). It lands in the D3D render state `0x422CDC`, which the runtime honors in `SwapFrame`.

## 2. Direct3D State (XDK 5849, inside the image)
| Address | Meaning |
| :--- | :--- |
| `0x422D80` / `0x422D78` | Device object / pointer to it |
| `0x422AE0` | `D3D__RenderState` (index * 4; 127 = presentation interval) |
| `0x4228D8` | Dirty flags |
| `0x421CC0` | Library's copy of the 192 vertex shader constants (hardware order), read by state blocks |
| `0x425228` | Stream table |
| device `+0x784`, `+0x794`, `+0x798` | Pixel shader object, vertex shader object, vertex shader handle |
| vertex constant c9 (register 105) | 256 in all components, set once at start (`0x2D6FC0`): turns the bone indices of skinned meshes into registers |
| `0x416F80` | The library's `CaptureStateBlock`: raises the shader reference counts by itself |
| `0x3CC00`–`0x3D570` | Headlight pool on the ground, drawn with signed blend operations |

The title inlines render state writes, so state must be read from guest memory and not only from API calls.

## 3. Movies, Sound, Files
| Address | Meaning |
| :--- | :--- |
| `0x3638D7` | Movie step: spins on `BinkWait` (`0x3ACDF0`), then `BinkNextFrame` (`0x3AD8D0`) |
| `0x4085C0` | XACT engine clock: reads the APU sample counter, a hardware register |
| `0x17A60` | `XGetFilePhysicalSortKey`: disc position used to order streaming reads |

### Music
- **The console's soundtracks** (discs the owner copied to it) are supported by the game itself, each as a choice of Options > Audio > Music. `0x1D3C0`, once at start, lists them with `0x325046` XFindFirstSoundtrack, `0x325027` XFindNextSoundtrack and `0x324EAF` XFindClose (shared with saves: a block marked `0x4E49434B` is only freed). Names go to the array at `0x4CB6B8`, playlists to `0x4CB6B0`; `0x4CB6A8` is the mode (0 the game's kinds, 1 soundtracks, 2 downloaded songs), `0x4AD81C` the choice in it.
- `0x3250FD` XGetSoundtrackSongInfo(soundtrack, index, id*, ms*, name, chars), `0x325325` XOpenSoundtrackSong(id, async). XACT plays the name `Direct:<soundtrack>:<index>`, and opens each song twice.
- **Radio** object: `0x1C270` (thiscall) loads its playlists when a city loads. `[+0x20]` holds six: hip hop, rock, techno, drum'n'bass, dancehall and, sixth, every kind (113 songs in San Diego); `+0x28` and `+0x30` the music of a race won or lost; `+0x18` the one in use, `+0x14` the song. `0x1CA60` draws one (`0x5EE70`), `0x1CB10` plays it again, `0x1D060` the next.
- **Playlist**: `+0x18` array of strings {characters, `u16` length, `u16` capacity}, `+0x1C` how many, `+0xC` the current one. `0x5F500` adds one (thiscall on the array, the string by value, which it frees). A name with `:` is handed to XACT as it is; the others get `Stream:`.
- **Notice of a song**: `0x1BDF0` shows the title of `0x1BD90` (thiscall(UTF-16 buffer, chars), only for soundtracks), else the text named as the song (`0x1BD10`).
- **WMA decoder**, reached only through `0x4260AD`, stdcall({name, file, offset, bytes ahead}, out): 0x94 bytes, constructor `0x426003`, vtable `0x4A5594`: Release `0x426077` (references at `+0x84`), Process `0x425F87` (packet {buffer, bytes, completed*, status*}; fewer bytes than asked end the song), Flush `0x425F23`, DoWork `0x425B8F` (bit 4 of `+0x40`: ready). `+0x10` channels, `+0x20` length in bytes. Always 44100 Hz, two channels, 16 bits.

## 4. Overrides and Hooks in Place
| Where | What |
| :--- | :--- |
| `src/game/files.cpp` | `sub_00017A60` returns the same position for every file |
| `src/game/player_songs.cpp` | The player's songs (`src/common/music/`) in place of the console's soundtracks, see 3: the four functions of XAPI and the decoder's object, whose sound is read ahead on a thread of ours. A song of the disc's keeps the game's decoder |
| `src/game/radio.cpp` | `sub_0001C270`: their names among those of every kind; `sub_0001BD90`: their titles there |
| `src/game/debug.cpp` | `sub_00019070` logs the game's fatal errors; `sub_001E2D40` prints its debug messages with `MC3_DEBUG`. For test runs: hook at `0x15ACFD` ends the opening movies as A would (the movie's name is at `[0x53F2E4]+0xE8`), hook at `0x1FA3F`, in the main loop, tells `src/input/script.cpp` when the front end (stage 7 at `[0x557ED0]+4`) or the city (2) is reached; 4 is loading |
| `src/game/test_views.cpp` | Test runs only: hour, weather and camera by environment variables, before `sub_00021D30` and `sub_00029FC0` put the city and its sky together |
| `src/game/options_menu.cpp` | Hook at `0x18D9AF` adds PC Options to Options, on the unused Video Options screen; `sub_0018B6D0`, `sub_0018B660` and `sub_0018B620` fill, title and update it; `sub_00160310` lets B go back a page first; `sub_000EA750` lends the title a text of ours; `sub_0018DB10` (steering sensitivity) also carries the steps and picks of our rows, which are in `src/menu/options_rows.cpp` |
| `src/game/controls_menu.cpp` | `sub_00191CD0` opens the port's controls screen over the game's controller screen, moves the camera for it and back; reads what each button does |
| `src/game/menu_wall.cpp` | `sub_0005E340` puts the port's drawing into the main menu's texture before the wall is drawn with it; hook at `0x5E403` makes that draw cover the wall instead of adding light to it; `sub_0005E770` and `sub_0005E8A0` (the wall is made, goes) keep its texture's address |
| `src/game/menu_mouse.cpp` | `sub_0034A4A0`: the mouse in every list, see 5 |
| `src/game/menu_list.cpp` | `sub_0034BD50` and `sub_003488B0`: lists that take each press at once, see 5 |
| `src/game/map_mouse.cpp` | `sub_000B2520`: the mouse on the city's map, see 6 |
| `src/game/picture_hooks.cpp` | The one set of `gpu::RenderHooks`: the wall's texture is made 1.85 times finer than the picture and is read without the spread taps |
| `src/game/made_pictures.cpp` | No override: the one `texturedumper::SetMaker`, which asks the three below |
| `src/game/font_pages.cpp` | The pages of every font, texts' and movies': 128x128 P8, told by their content, opacities of 4 bits written as 8 (`a * 17` or `floor(a * 16.5)`). Their shapes are redrawn by `src/menu/fine_letters.cpp` each letter by itself, on threads (`src/game/redrawing.cpp`), about 20 ms a page at 1080p, with the game's own page shown until then. The race's countdown digits have other opacities and the soft black pages behind letters are all black: both stay |
| `src/game/letter_boxes.cpp` | Where each letter is on a page, from the fonts: `sub_00066CA0` (through `translation.cpp`) and `sub_000EBDA0`. In the movies' fonts a letter fills its box and one clear pixel parts it from the next, so the soft edge of an enlarged one was cut off flat. `sub_00066C10`, cdecl(x, y, scale), writes one corner, its texture place in `0x559A64` and `0x559A70`; with `text_sharp` the box drawn is half a pixel of the page larger on each side |
| `src/game/menu_pictures.cpp` | The menus' pictures by key, chosen with `tools/pictures.py`: 550 drawings (`menu_pictures.inc`) and 479 photographs (`menu_photos.inc`), drawn anew by `src/menu/fine_pictures.cpp`, which smooths along edges and sharpens across them. At three times the size 22 ms for one of 64x64, 0.3 s for the logo (512x128) or half a loading screen (256x256; two halves, side by side); photographs stop at four times. They come in BC1 to BC3, unpacked here |
| `src/game/button_pictures.cpp` | The game's 32x32 button pictures and the signs on the pages of `smallspace` and `smallspacenooutline` drawn anew |
| `src/game/key_prompts.cpp` | Keys in place of buttons: `sub_000EAE40` (every text), `sub_00066F60`, `sub_00067310` and `sub_00063D40` (texts of the movies), and the pictures of buttons, known by the hash of their pixels, swapped in the render hooks for those of `key_textures.cpp` |
| `src/game/fill_window.cpp` | The picture takes the whole window, see 6: `sub_002BD990`, `sub_002D5380` |
| `src/game/wide_picture.cpp` | Ultrawide, see 6: `sub_002D2290` (video mode), hook `WideLayout` at 12 branches and `sub_000B8770` (layouts chosen by a width of 720), `sub_002D4F10` (viewports), `sub_000BD810` (the map's place), `sub_00154B20`, `sub_000AFA30`, `sub_00144E60`, `sub_00135B90` (drawn in the middle), `sub_00139730`, `sub_0001B9D0` (movies, loading) |
| `src/game/hud_notice.cpp` | `sub_000D0E70`: the blue notice without the television's border |
| `src/game/race_display.cpp` | The race's display without stretching, by size and margin, see 6: hook `DisplayPart` at the 21 places in `0xB6D00` that draw a part, `sub_000B6D00`, `sub_000D14D0` (the arrow), `sub_000B4720` (messages in the middle); the render hooks move viewport and clears |
| `src/game/gauges.cpp` | Our pictures of the gauges (`src/menu/gauge_art.cpp`), known by the hash of the game's; `sub_000DA300` (speedometer set up) has them drawn, `sub_000DA500` (drawn) moves the needle for km/h |
| `src/game/display_shader.cpp` | Shader hooks: textures of the display read with a filter that keeps edges |
| `src/game/city_map.cpp` | `sub_000BAC30`: the city's picture on both maps moved over its streets, see 6 |
| `src/game/text_entry.cpp` | `sub_00131100`: the letters typed, for the on-screen keyboard, see 5 |
| `src/game/effects.cpp` | Leaves out each of the game's effects by its setting in `src/common/effects.h`, see 7 |
| `src/game/car_shadow.cpp` | Soft shadow of the race's cars, see 7: `sub_00106E30`, drawn by the render hooks' `Command` from the depth |
| `src/game/scene.cpp` | Hook at `0x92970`, before each phase of the city: reads the camera and sends `ambient_occlusion.cpp` and `car_shadow.cpp` ahead of the cars (phase 0x10). Hooks at `0x92AF0` (road and its console reflections drawn) and `0x2BEE57` (glows of lights drawn) send `wet_road.cpp` its two halves; `0x2BEAAE` (a view is cleared) and `0x2BEFAE` (drawn but for its display) open and close `scene_pass.cpp`; `0x33340E` (the picture cars reflect is made) sends `paint_map.cpp` |
| `src/game/scene_pass.cpp` | Between those two hooks the render hooks give the game copies of its picture and depth: with room past white (16-bit floats) for HDR, and for upscaling smaller ones, moved by part of a pixel for FSR 3 and DLSS; at the end they are enlarged. `motion.cpp` works out what moved; where the road shows more of a reflection than of itself, how that moved: `wet_road.cpp` tells how far what it reflects is, and the city or a car is looked for there, mirrored. The marks of tournaments are drawn after all this, with the display (`0x1C8DB0`), so the game gets the depth back too |
| `src/game/materials.cpp` | Before phase 0x10, on the picture of the city alone: relief, grain and puddles, and `Faces()`, each pixel's direction and share of a puddle, which `city_lights.cpp`, `wet_road.cpp` and `ray_reflections.cpp` go by. The road's alpha has dry spots of a texel, so wetness is judged by what is around |
| `src/game/car_paint.cpp` | Hooks around the draw of each material (see 7, Materials) put its name in vertex register c-96, and the shader hooks write a clear coat and the shine of up to 16 lamps into the console's shaders (`car_paint_hlsl.h`): surface and place go in COLOR2 and COLOR3, which cars leave free. In the garage a room takes the place of the lit city (see 7, Garage). `picture_hooks.cpp` joins it with `display_shader.cpp` |
| `src/game/car_paint.cpp`, damage | `sub_000F9D00` puts how scratched each zone is into x of registers 118 on, `sub_000F2900` holds back the console's scratched picture, and `car_damage_hlsl.h` draws the scratches, see 5, Car damage |
| `src/game/window_rooms.cpp` | Hooks around the draw of each wall with windows (see 7, Windows) put how its picture is laid out, and the view matrix, in vertex registers c-96 to c-93, and the shader hooks set that picture back from the glass and reflect the street in it. A table by texture key says which pictures are sheets of small windows, ceilings, or things close to the glass; others are taken for a shop |
| `src/game/light_beams.cpp` | After the fog and before the glows: what the air sends to the camera of each lamp in the picture, at half size, laid over the scene by its depth. Takes the lamps of `light_sources.cpp`, as `city_lights.cpp` does, and how thick the air is from `weather.h` |
| `src/game/clouds.cpp` | Before the fog, on the sky's pixels (depth 0): the console's dome softened for its colours, a layer of clouds followed at half size through a map of noise made once, laid over it with the bolt of `lightning.cpp` |
| `src/game/sun_moon.cpp` | After the clouds, on the sky's pixels: a disc for the sun or moon where the game has its glare, the moon higher up, behind what `clouds.cpp` found. `Now()` tells way, colour and strength of their light |
| `src/game/city_shape.cpp` | Heights of the whole city: some of its blocks (see 7, Blocks) are drawn each frame with every draw stopped at the render hooks, where the triangles are read; a thread lays them over a grid of 2048 x 2048 cells |
| `src/game/city_shade.cpp` | From those, turned to the light, how high the shadow reaches over each place, made once for each city and hour. One look tells whether a wall, a car or the air is lit |
| `src/game/sky_light.cpp` | Before `city_lights.cpp`: the light of sun or moon on what faces it, by that shadow, and with ray tracing by rays near the camera; and the beams, which `light_beams.cpp` lays with its own. Not in the front end, whose texts stand on a wall |
| `src/game/sun_rays.cpp` | With the air of `light_beams.cpp`, only where the disc is in or near the picture: from each pixel the way to it is followed over the picture, and what the sky lets through there is what the air sends on |
| `src/game/street_air.cpp` | Wind with gusts, by the weather, and the wake of each car near the camera: what moves steam, litter and trees. Stepped once a view by `scene.cpp` |
| `src/game/steam.cpp` | Puffs from manholes in roads, where two pavements face each other, drawn by `puffs.cpp`; the covers by `litter_pass.cpp` |
| `src/game/litter.cpp`, `src/game/litter_pass.cpp` | Leaves and paper along the edges of the pavements (`pavements.cpp`), along the game's own litter lines and under trees; placed by their number, so always the same. One that lies is painted on the ground by the depth, one that flies is a sheet of its own |
| `src/game/trees.cpp` | `sub_0019A440`, thiscall(phase) on a prop: the axes of those whose name holds `_tree` are bent while it draws |
| `src/game/people.cpp` | More people, see 8: `sub_00227FE0`, `sub_002273E0`, `sub_002232B0` |
| `src/game/people_falls.cpp` | `sub_00226100`, `sub_002257B0`, `sub_00223C00` and the hook at `0x2241AA`: people whom a car touches fall, see 8. Their body is `ragdoll.cpp`, 17 points held together, which knows nothing of the game but `city_rays.cpp`, the search for a wall that `free_camera.cpp` shares |
| `src/game/event_lights.cpp` | Lights for `light_sources.cpp` that no glow of a lamp gives: particles of cars and sparks, those near each other as one; neon at `sub_000FA5A0`; and light bars, told from other turning lamps by who calls `sub_00097250` (see 7, What burns) |
| `src/game/lightning.cpp` | Strikes in rain: sets the game's own flash (see 7, Lightning) once a view before the sky, tells `clouds.cpp` where, and lights the city by the direction of its walls |
| `src/game/motion_blur.cpp` | On the finished picture, by what `motion.cpp` found to move: first each wheel of the race's cars along arcs around its axle, then the rest along its way, the farthest movement near each place told by tiles. In seconds of exposure, so it is the same at any frame rate |
| `src/game/depth_blur.cpp` | In replays (`replay::Running()`): sharp at the race's car nearest the middle, softer before and behind it, at half size. Left out where the camera sits on or in a car |
| `src/game/lens_drops.cpp` | Drops on the camera's glass, the last pass before the display, by how hard it rains (`rain::Fell()`) |
| `src/game/replay.cpp` | Keeps the length of each frame of a race and gives it back in the replay, see 1: `sub_00023DC0`, `sub_00023D50`, `sub_0002DAC0` |
| `src/game/tyre_smoke.cpp` | Clouds a wheel leaves, for `puffs.cpp` to draw, on a dry road. The game makes some 19 puffs a second at a wheel whatever its speed, and next to none of a car that slides at speed, so of its puffs of tyre smoke (part 54) only the place and colour are taken: they tell which wheel smokes. Clouds are as close as the wheel's way is long; a rear wheel also begins by itself from 1.6 m/s sideways (a bend at 90 km/h gives 2 to 3.5). Puffs far from any car of the race are drawn as the game has them |
| `src/game/rain.cpp`, `src/game/puffs.cpp` | Between the glows and the sparks: from the city's end to `0x2BEEB2` the game's own draws of rain sheets and splashes (told by the hash of their texture) and of smoke, dust and spray (told by the part of the particle picture, see below) are taken out in `TitleDraw`, and drawn by passes of our own whose vertex shaders place each drop and puff. `air.h` is what they share: view, world and lamps. The game still decides where each puff is and how strong the rain, by the alpha of its sheets. It makes a puff at its full strength, fades it in a straight line and has 300 at most, dropping some early, so `puffs.cpp` follows each between frames to bring it up slowly and let a dropped one thin out |
| `src/game/bounced_light.cpp` | After the lamps and before the fog: at half size, the light each place gets from what is around it, by horizons over the picture or by rays (`ray_bounce.cpp`), evened out along the surface and laid on in its own colour. `bounce_hlsl.h` says how much a colour shines: the game has no list of what does. Runs in the garage too |
| `src/game/picture_look.cpp` | Glow, colour style and the curve from HDR to the screen, over that copy as it closes, before any upscaler, which expects colours that end at white. Pixel shaders still end at 1 (`ShaderHooks::Output`): only blending adds past it |
| `src/game/free_camera.cpp` | `sub_0001DD90` and `sub_002C4A00` (thiscall on a player's cameras: the one shown goes to the picture) see that camera turned around the car, and the game's own is put back after each |
| `src/game/ray_scene.cpp` | Ray tracing: the render hooks collect the shapes of a view as they are drawn (`ray_mesh.cpp` reads their vertices), from the clear of the view to its glows. `ray_shadows.cpp` serves `city_lights.cpp`, `ray_occlusion.cpp` serves `ambient_occlusion.cpp`, `ray_reflections.cpp` serves `wet_road.cpp` and draws on cars, `ray_bounce.cpp` serves `bounced_light.cpp`, `ray_beams.cpp` serves `light_beams.cpp`; `ray_look_hlsl.h` is what a ray sees where it hits |
| `src/game/ray_blocks.cpp` | Teaches the ray world the blocks and lamp posts near the camera that the game does not draw, so that they still cast shadows and show in puddles (`city_blocks.h` reads the blocks). `ray_scene.cpp` leaves out tyre marks, glows and dust, which are new shapes in each frame and used to fill the world |
| `src/game/car_lamps.cpp` | The glow of cars' lamps does not grow with the distance, see 7: hooks at `0x95C7B` and `0x95AAB` |
| `src/game/draw_distance.cpp` | Objects, traffic and people from farther away, and the race's cars in detail, see 8: `sub_0019BF50`, `sub_00073490`, `sub_00223A30`, hooks at `0x19C1F7`, `0x19A741`, `0x19A766` and `0xFDE37` |
| `src/game/movie_lock.cpp` | `sub_00064060`, `640D0`, `641C0`, `64550`, `64670`, `64940`, `64BA0`: one thread at a time in the Flash player, whose globals (`0x501410`–`0x5014D8`) each of them sets and clears; the loading screen's thread crashed the game's. `64550` starts a movie, whose time is then set ahead by `frame_rate::MovieLead`: the game moves it on by one step and writes its variables, and with steps shorter than the console's the movie's first frame came later and put its samples back (the garage's $123,456,789) |
| `src/game/startup.cpp` | `sub_001A1950`, the whole game: the disc is mounted and nothing is drawn yet, so the menu fonts and the texture made of them load here. Hook at `0x1B9E9`, in the thread of the legal screen and the loading ones (`0x1B9D0`; `0x1ADD0` puts each together, where the count begins), holds back "loaded" (`+0x4004`) until its movie has faded in: the movie's script stops at once when `StartOfTransitionOut` is set, and here loading takes under a second |
| `src/game/language.cpp` | `sub_003262C9`, `sub_003262F2`: a European 60 Hz console when the language is not English |
| `config/game.toml` | `BinkWait` / `BinkNextFrame` named by hand; `[[hook]]` at `0x4085D7` → `ReadSampleTime` |

`0x1E2D40` is a bare `ret` shared by every empty function of the game, so its override must check that the argument is a format string.

## 5. Menus (for scripted input)
Main menu order: Career, Tokyo Challenge, Arcade, Networking, Race Editor, Go to Garage, Options, Quit Game. "Go to Garage" asks for confirmation with **No** preselected.

The camera flies between menu screens along `anim/t_<from>to<to>.anim` (`t_mtoc` = main to career), at elapsed / length: `0x50F160` / `0x50F168`, in seconds. The length was 3.0 in a capture; the class default is 1.0 (`0x158DD8`), and the tuning names are "Menu Transitions" and "City Transitions" (`0x1597A0`).

### The main menu's wall
In the front end (`[[0x557ED0] + 4]` = 7) the whole menu is a texture on a rectangle in the city: `0x5E2E0` makes it the target and clears it, `0x139730` draws the Flash movie, `0x154B20` the list, and `0x5E340` puts the target back and draws the rectangle. The pause menu draws the same things straight on the screen.

- `[0x501234]`: `+0` the texture (512x512, scaled with the render resolution), `+4` its depth, `+8` the four corners in the city: upper left, lower left, upper right, lower right. The texture is used from 0.01 to 0.99. San Diego's Options wall is 50.8 by 45; other screens and cities have their own.
- That texture is 512 high and the picture 480, so the runtime takes it for a glow being made smaller (`TapBox` in `backend_common.cpp`) and spreads each reading over 3 console pixels, which blurs every menu. `RenderHooks::Sample` turns it off. `Sample` gets virtual addresses, `MakeTarget` physical ones.
- The rectangle is drawn with **addition** (one, one), so dark colours are see-through: the wall shows in them.
- Blending goes through a cache: wished `0x507A94`, set `0x507B1C`, bit 8 of `0x507BA4` when they differ, applied by `0xE2B90`. 1 is addition; with `0x4000` the low half is the source factor and the high half the target's, as Direct3D has them.
- Camera: `0x1634F0`, thiscall(screen id) on the screen stack, flies to a screen's place, by `0x158AB0`, thiscall(position, look at) on `[0x50F15C]`. Each screen has both points for 12 cities. The picture is 0.708 high to each side, a unit ahead.

### Lists and the pointer
Every menu's list is one class (drawn by `0x167DD0`, vtable `+0xBC`), laid out on 512x512 on the wall and on 720x480 elsewhere.
- Fields: `+0x4C`, `+0x50` its corner, `+0x5C` height, `+0x60` row height, `+0x58` columns (`0x18` bytes each, width at `+4`), `+0x234` how many, `+0x230` rows a page holds, `+0x238[page]` rows there are, `+0x248` rows (16 bytes; `+0xC` flags: 1 cannot be selected, 2 left and right change it), `+0x25C` the page shown, `+0x268 + page * 16` the selected row, `+0x300` what it does (0 still, 1 and 2 sliding to the row before or after, 3 to 6 opening and closing), `+0x334` steps still to go, `+0x354` rows gone without a stop, which shorten the slide from 0.25 to 0.13 s.
- A step, `0x34B300`, thiscall(), goes by the bytes `+0x330` (next) and `+0x331` (previous); the row is selected as the slide begins. While it slides the original drops new presses of up and down, and every screen drops all buttons, as `0x3488B0` ("stands still") says no.
- An input source holds a byte a button at `+0xC4`, and at `+0xD0` as it was a frame ago; events go out for A, B, Start, Back, X, Y, left, right, L, R in the order of the table at `0x206400`. Start counts as A in lists, but closes the pause menu.
- `0x349150`, thiscall(page, selected, top, &y, &first, &last): the first row's place and the rows in sight. `0x348AF0`, thiscall(row, page or -1), selects.
- `0x34BD50` reads the buttons, for a visible list with an input source (`+0xE4`) only. With a pointer object at `[0x568294]`, which nothing on the console makes, it first asks `0x34A4A0`, thiscall(&says), how many selectable rows to move.
- Over a race the game's state (`[[0x557ED0] + 4]`) stays 2 in the pause menu: what tells is the screen stack, visible (`+0x44` bit 0) while a menu is. Screens without a list: `0x29` the title, `0x31` the city's map.
- The garage's main screens are pictures that go around, by left and right, not lists.

### Menu screens
`[[0x50F148] + 0xC]` holds them: `+0xC` the screen stack (current id at `+0xD8`), `+0xFC` the one list every screen fills, and each screen (`+0x20` Options, `+0x34` Video Options, `+0x6C` Game Options...).

| Address | Meaning |
| :--- | :--- |
| `0x163830` / `0x163C40` | Open a screen, thiscall(id) on the stack / go back. Ids: 8 HUD, 9 audio, `0xA` video, `0xC` controller, `0x32` cheats, `0x3C` camera, `0x41` game, `0x42` credits |
| vtable `+0xD4`, `+0xDC` | Show(bool) and fill the list. Options `0x18D4A0`, `0x18D610`; Game Options `0x18DBE0`, `0x18DD50`; Video Options `0x18B660`, `0x18B6D0` |
| `0x348BE0` | Add a row, thiscall(row, 0, kind, action[4]) on the list: kind 0 is picked, 2 stepped left and right. The action is object, method, argument, 2 (`0x20ED00` builds it); a kind 2 method gets -1 or 1. A list has room for 20 rows (`+0x230` is what a page of it holds), but PC Options showed only 16 and lost the rest without a word: keep a page to 12, which fit without scrolling |
| `0x348D70` | Row text, thiscall(row, column 2, wide text) on the list, copied, 64 characters |
| `0xEA750` | Find a text by its key, thiscall(key) on `0x507E08`: wide text at `+8`. `0x154E40` sets the title from a key |
| `0x160310` | Buttons on a screen: `0xC0000BB8` A, runs the row's action unless it is kind 2; `0xC0000BB9` B; `0xC0000BBC` / `0xC0000BBD` left / right, only for kind 2 |
| `0x15FB40` | Reads a screen's `.ui` file into it: X, Y at `+0x60`, row height `+0x64`, text offset `+0x68`, zoom `+0x6C`, then the camera of each city, from `+0x98` and `+0x128` |

The lists are drawn with `fonts/smallspace.fonttex`: from byte 44 a count, then 10 bytes a character with its code first (154 of them; no `` ` `` nor `´`). A character it lacks shows as nothing.

A text smaller than its layout expects moves up: the offset has to follow the zoom, or the list cuts the first row.

Buttons shown under a front end menu: `0x139520`, thiscall("MenuOptionScreen", set) on `[[0x50F15C] + 0xFAC]`. Set 1 is OK and Back; the 5 of Video Options shows nothing new. A screen left by going back updates once more after the next one is in view, and the controller screen writes its title and set then.

### Texts and button prompts
- Texts: `0xEAE40`, thiscall(x, y, wide text, scale x, scale y, layout, draw, out) on the font, both measures and draws. The table is `fonts/mcstrings_x.strtbl`; START and BACK in capitals are only ever the buttons.
- Signs in the fonts: `⊗` A, `∆` B, `⃞` X, `〇` Y, `╚` white, `╝` black (plain balls on the console; `pad_button.cpp` letters them LB and RB, or L1 and R1), `└` and `┘` the triggers; as triggers also `½` `¼` in French, `¥` `¼` in Spanish, `░` `▒` in Italian. A text of ours must not use those five for anything else.
- Flash movies (`flash/*.xbck`): fixed text `0x66F60`, thiscall(placement, movie), a list of 16-bit commands at `+0x20` (1 font and size, 2 colour, 3 across, 4 down, 5 glyphs); changing text `0x67310`, the same call, font number at `+0x18`, UTF-8 text at `+8`, what the game set comes through `0x63D40`, thiscall(buffer, size). The game sets it with `0x1395E0`, thiscall(name, UTF-8) on `[[0x50F15C] + 0xFAC]`, as the title screen does with `PressStart`.
- A movie's symbols are at `[[0x501418] + 0x10]`. Font: `+0x10` codes, `+0x14` widths, `+0x18` a glyph for each ASCII code, 0 for none. It draws 24-byte vertices (position, colour, u, v), four for a picture.
- The map's buttons are one 16x16 disc in the button's colour (A `90BC00`, B `F89880`, X `0064CC`; other colours are its legend) with a letter over it; its triggers are drawn frames with `L` and `r`. The garage's Back is the word with an untextured disc and triangle after it. The HUD's box is one picture for each language, `texture_x/hud_messageon_*`, kept upside down.

- Pages of a font (`fonts/texture_x/<font>_NN.tex`) are 128x128 in 256 colours; `_NNs` has the black behind the letters at the same places, in 16 colours, the rest of its palette filled with the last one. Only `smallspace` and `smallspacenooutline` have the Xbox signs, others kept those of the PlayStation. A page is a different texture in Portuguese when it gained letters (04, 04s, 05).

### On-screen keyboard
One object for every text: `[[0x50F148] + 0xC] + 0x130`, vtable `0x4A3A38`; cheats (`0x192940`), names and races use it.
- Of it: shown `+0x44` bit 0, done `+0x4B`, left `+0x4C`, capitals `+0x4A`, has capitals `+0x52`, without signs `+0x54`, empty allowed `+0x50`, space `+0x51`, selected key `+0x5B`, longest text `+0x74`, text `+0x23C`, 100 keys from `+0xAC` (kind `+2`, 5 is a sign; what it writes `+8`, as a capital `+0xC`).
- `0x3504C0` updates it and asks `0x131100`, cdecl(buffer, size), for letters typed on a real keyboard: a function left empty in the game, which returns 0 and is shared by many, so tell this call by its return address, `0x3505BD`. 8 is backspace, 10 done, 32 space, the rest is looked for among its keys. `0x34FB40` presses one, `0x350120` reads the buttons.

### Controller layouts
`0x4731B8` lists {action, key of its name}, `[0x4732F8]` of them; `0x190010`(action) says which stay out of the list. The layout in use is `[0x2693D0(player) + 0x18]`, and `0x558848 + layout * 0x140 + action * 8` holds {device, key}: 6 buttons by a PlayStation mask, 8 triggers (8, 9), 9 sticks. The table of keys is in `src/game/controls_menu.cpp`.

### Language
`0x53F2CC` is the index into the string tables: 0 English, 1 Spanish, 2 French, 3 German, 4 Italian (6 Japanese, never picked). `0x268C90` keeps it at 0 on a console with NTSC-M video, and `0x559960`, set for PAL video (`0x2D2477`), is needed for the other tables to load. `XGetVideoStandard` is `0x3262C9`, `XGetVideoFlags` `0x3262F2`; without the PAL-60 flag the game steps at 50 Hz. The defaults of the settings (`0x26C320`) turn the movies' subtitles (`0x53F5DA`) on in any language but English.

### Car damage
Read from the code and checked by forcing values on one car, an Eclipse. How much a car is damaged is not changed by the port, only how scratches look and the dents are lit.
- A car has 16 zones (`tune/vehicle/customdata/<car>/<car>.damage`, read at `0xF4D86`, count at `+0x1828` of the custom car `[car + 0x2F0]`), and windows apart (`+0x264C`). A zone is `0x34` bytes: how dented `+0x2304`, how scratched `+0x2308`, both held to 0..1, then its middle and radius.
- Every vertex of the body carries a displacement (`v3.xyz`) and its zone (`v3.w`). `0xF9D00`, thiscall, sends 16 constants from register 118 on, `w = min(1, 1.25 * dented)`, and the vertex programs add `w * displacement`: the metal bends by geometry. A copy of all zeros follows for the wheels.
- `0xEF6E0`, thiscall(zone, dent, scratch, .), adds to a zone, half of what it is given, and some to its neighbours. `0xF28A0` fills every zone when the car is wrecked; `0xF2900` copies the scratched paint into the car's texture, zone by zone.
- A hit (`0x1027D0`, force in `0x102380`) moves a zone it touches only part of the way to the car's whole damage over `MaxDamage` (`.vehdamage`: 250000 to 700000), so a car is never more dented than it is near its end. Below `FatalBlow` such a hit stops at `MaxDamage - 1`.
- The displacements still look right at 1, and at 2 on that car.
- The picture over the paint (`+0x1804`, 256x256 for a player's car) holds the vinyl. `[[0x509E1C]]` has two lists of pictures by the vinyl's number (`+0x1200`, 0 none; `+0x1224` if `+0x1220` is set): clean at `+0xC`, the same scratched at `+0x8`. Past a threshold `0xEF6E0` sets a zone's byte `+0x263C`, and `0xF2900` then copies that zone's rectangles from the scratched one and sets `+0x262C`. Byte `+0x3132` has the clean one loaded and copied again (`0xF5BB0`), which is what a repair (`0xEF670`) asks for. Cars with `+0x121D` 0 have no picture of their own, and those with `+0x121F` or `+0x1220` never get scratches. `0xF5E10` does all this for each car, each frame.

### Portuguese
The game believes it is in English (`language::Console`); `src/game/translation.cpp` swaps the texts by a code of the English one.
- Text table: `0xEA320`, thiscall(stream, group mask, keep its id), reads one record; its text, 16 bits a character, is allocated at `+8` (`0x1B3B90` allocates, `0x1B3C00` frees). A text's id is a hash of its key (`0xEA710`), `0xEA750` finds the record.
- Subtitles: `0x360D20` reads `tune/subtitle/*_x.csv`, one byte a character; the line is copied at `0x361048`.
- Fonts of the texts: `0xEBDA0`, thiscall(name, .), glyphs at `+0x64`, 12 bytes each, and the glyph of each character at `+0x6C`. `smallspace` lacks Â Ã Ê Õ ã õ, painted into its pages as `0x2D7710`, cdecl(name, .), reads them: width `+0`, height `+2`, kind `+6` (1 whole colours, 5 and 6 palettes of 8 and 4 bits), pixels `+0xC`. Textures of the pages at `[+0]`, how many `+4` (16 bits), the first glyph after each `[+0x20]`. A texture of the library has its D3DTexture at `[[+0x14] + 8]`. `smallspacenooutline` has no clear pixels between letters.
- Fonts of the movies: glyphs without Â Ã Ê Ô Õ ã ô õ, the small ones with a circumflex and a tilde alone, the large one of the pause menu without. Characters at `+0x10`, count `+8`, sizes drawn as pictures from `+0xA0`, each with its boxes at `+4` (12 bytes: place on the page, then left, top, right, bottom). `0x66CA0`, thiscall(x, y, scale, number) on a size, draws one. A size: textures `+0`, boxes `+4`, how many `+0xA` (16 bits), the page of each `+0xC` (0 with one page), pages `+0x10`.
- Titles of the menus (`0x154E40`) wrap past about 12 capitals: keep them short.
- The map's title is four pictures for each language, listed in `tune/navtitlexbx_*.txt`.

## 6. Picture Size and Race Display
- Video modes: `0x4B4D80`, four of 0x10 bytes (width, height, two flags, shape at `+8`, available at `+0xC`). `0x2D2290` takes the last one available and fills the presentation parameters `0x558BF8`, width `0x4B4D60`, height `0x4B4D64`, pixel shape `0x4B4E88`. A wider mode widens the view, its culling and the race's display by itself; only layouts chosen by "is it 720" need help.
- Cameras: `0x2D4AE0`, thiscall(degrees up and down, shape, near, far), keeps the view up and down and works out the sides from the shape; 0 takes the viewport's, at `+0x128`, which `0x2D4F10` alone writes, from width / height * pixel shape. So the pixel shape can change at any frame: `src/game/fill_window.cpp` does it, in `sub_002BD990` (the city's frame) and `sub_002D5380`.
- Viewports: `0x2D4F10`, thiscall(x, y, width, height, near, far), keeps its rectangle at `+0x160`; `[0x558BB4]` is the one in use, `[0x558B90]` the flat full screen, `0x2D5380` puts one in use. Lists (`0x167DD0`, `0x168A50`) save the rectangle and set it again, so a full-width one must pass unchanged or it moves on every frame.
- A frame, `0x1F510`: state `[[0x557ED0] + 4]` is 7 in the front end, 5 in the garage (`0x144E60`), 3 paused. `0x154B20` draws the menus over a race, `0x2BE8E0` calls the race editor's (`0x135B90`) and the race's display (`0xB6D00`), and `0xAFA30` in it the open map. Loading screens are drawn by a thread, `0x1B9D0`.
- Texts go to the graphics chip as commands which the runtime reads at the next Direct3D call: to know who drew them, make it read them with `D3DDevice_MakeSpace` (`0x416850`).
- Anchors: `0xB7080`, thiscall(anchor, x, y), places the display's parts a twentieth of the picture away from its sides, the border televisions cut. Blue notice (`hudIndicator`, vtable `0x451DE0`): state `+0x54` (0 hidden, 1 waits, 2 comes, 3 shown, 4 goes), hidden middle `+0x10`, shown `+0x58`, shown from its anchor `+0x60`, size `+0x4C`; `0xD0E70` gives its middle now, `0xD1010` draws it.
- The race's display, `0xB6D00`, called at `0x2BF051`, draws each part by its vtable `+0x28`. Of a part: place `+0x10`, `+0x14`, anchors `+0x18`, number of its own `+0x1C`, shown `+0x28`, texture `+0x38`. Anchors: 0 gauges, 1 small map, 2 large map, 3 mirror, 4 time and position, 5 the right's, 8 blue notice.
- Gauges: speedometer drawn by `0xDA500`, set up by `0xDA300`, needle's way for a mile an hour `+0x3C`; revs `0xD3C20`, `0xD3A50`; nitro bar `0xD29E0`; the player's colour goes into their palettes in `0xDC040`. `0x182660` writes speeds and distances with a unit, only in the statistics of Xbox Live.
- The arrow to the next checkpoint is a model before a camera of its own, moved aside for a wide screen (`[0x53F2E0] + 0x50` is how many play).
- Maps: small `0xC3660` (vtable `0x450850`), large `0xC3E70` (`0x450900`). Matrix `0xB9310`, city's picture `0xBAC30`, icons `0xBFFB0`, the player's triangle `0xBB680`; city `+0x90` (0 San Diego, 1 Atlanta, 2 Detroit, 3 Tokyo). The picture is laid between bounds at `0x507380` + city * 32 (least and greatest x, then z at `+0x10`), written by `0xBC800` from constants. The pictures (`resources/city/hudmap.xbpf`, 256x256, 9 to 13 m a texel) do not match these bounds: their streets are 7 to 15 m off the pavements of `city/*/*.graph`. Cars and marks are right.
- The map's screen, the navigator, also owns the race's display: opened by `0xB2F80`, its frame `0xB2830`, its buttons `0xB2520`; map `+0x1F0`, city shown `+0x320` (`0xB2480` changes it). Marks of a city at `+0x1E0` + city * 4: count `+0x10`, list `+0x18`, chosen `+0x1C`; a mark has its title `+4`, race `+0xC`, place on the menu `+0x28`, `+0x2C` and kind `+0x30`. `0xB1B70` shows the one chosen. The labels are a Flash movie, `+0x2B4`, whose variables are listed at `0x4B0580` (24 bytes each, name `+0xC`): ShowRace `+0x70` (0 marks, 1 a race's box with its question, 2 tutorials), ViewMovie `+0x74`. Its questions open at No, and up and down both go to the other answer.
- Menus are laid out on `[0x4B4D60]` by 480: 720 wide in 16:9 and in the middle of anything wider, 640 in 4:3.
- Memory: the game takes a fixed heap of 47 MB, and three surfaces of width * 480 * 4 beside it. Free of the console's 64 MB: 1.9 MB at 16:9 with the runtime's ring of 4 MB. `menu_wall.cpp` keeps a copy of ImGui's font texture there: one of 2048 across (pages of letters made larger in `game_font.cpp`) left no room for the heap, and the game did not start.

## 7. Effects of a Frame
The race's frame `0x2BE8E0` draws the city (`0x9B360`, `0x92960`) and then each effect with its own call. `0x92960` runs the phases, bits 1 to 0x800 allowed by the mask `0x4B0170`, over 18 parts at `[0x507104]`: phases at `+4`, on at `+0x10`, drawn by vtable `+0xC`, thiscall(phase).

- Parts: 0 sky, 1 road studs, 2 and 3 blocks (vtables `0x44E7D0`, `0x44E770`), 4 props (`0x4658B8`), 5 traffic, 6 trains, 10 the race's cars, player and rivals, 11 litter and leaves, 13 headlights, 14 speed blur.
- Phase 4 is the picture the wet road reflects, put on the road by `0x3316F0`. The player's car also places its neon in it (`0xFA5A0`), so cars must stay. It is 256x256 and holds only the sky and a hand-placed streak for each lamp, and is added with the destination's alpha (`D3DBLEND` 0x304, 1): the road's textures write how wet each pixel is in the picture's alpha, which later draws overwrite. Not made in split screen. The blocks' other phases are their ordinary drawing.
- Phase 8 is the picture cars reflect: begun by `0x331C30`, finished by `0x332EF0` (its first rectangle, `0xE37D0`, writes only alpha; then the sky, `0x9E000`, and an overlay, `0x332810`), highlights by `0x332460`, a dot of four pixels for each lamp, which `0x95F00` draws from the glows (`+0x2C0` counts them); `src/game/paint_map.cpp` leaves them out where lamps shine on cars, and blurs them else. Left unmade it holds noise, so without reflections it is cleared (`0x2D1850`); the rectangle alone respects depth and would keep the buildings. It is 256x256 with neither smoothed edges nor mip levels, so curved panels turn floors and lines into flickering stripes: `src/game/paint_map.cpp` blurs it right after the overlay, its last drawing.

- Order after the city: glow (one player), haze, glows of lights, smoke, rain, sparks, light trails, sun glare, speed blur.
- `[0x53F2E0]`: `+4` time of day, `+8` weather (0 clear, 1 cloudy, 2 rainy), by the names at `0x4B3714` and `0x4B3720` (`src/game/weather.h`).
- Fog: linear by vertex, set for each city, time and weather: colour `+0xC`, start `+0x18`, end `+0x1C`, threshold, clamp, scale to `+0x2C`, then the same indoors, in a structure whose fields `0x9D710` names. It ends 1290 to 1690 m away. The render state `FogColor` still has its colour at `0x2BEC60`, where `distance_fog.cpp` takes it.
- Lightning: the sky, `[[0x50715C] + 0x444]`, has a flash that brightens it and the fog, start `+0x9C` on the clock `0x53475C`, on or off byte `+0xA8`, strength `+0xBC`, and settings for it with each sky, but nothing on the Xbox sets it off. The hour, 0 dawn, 1 midnight, 2 dusk, is `[[0x53F2E0] + 4]`, the weather `+8`. Sun or moon glare: `[0x50710C]`, yaw `+0x90`, pitch `+0x94`, strength `+0x74`.
- Lamps: there is no list of lights, only of glows, `[0x50710C]`: 350 of 0xB0 bytes from `+0x2C4`, emptied as they are drawn. Every glow passes by `0x95F50`, thiscall(glow), before those that face away are dropped: colour and strength `+0`, axis `+0x58` (light goes the opposite way), place `+0x64` (moved towards the camera there), size `+0x70`, one-way byte `+0xA4`, shape byte `+0xA7` (8: a cone hangs from it, as from street lamps on an arm; San Diego's round and wall lamps have none, like those of signs; traffic lights are one-way). Who offers it, by return address: city lamps `0x99B89`, traffic's headlights `0x97637`, tail and brake lamps `0x9781B`, `0x979EB`, tail lamps of the race's cars `0x97216`. The race's cars offer no headlights of that kind; `light_sources.cpp` puts them at the front of the box, against the axis along.
- What burns: `[0x4D6308]` holds the particle systems, `+4` on, count `+0x404`; one with vtable `0x44BAA4` or `0x455ECC` has its first particle at `[+4]` (u16, 0xFFFF none), its pool at `+0xC`, rule `+0x10`, count `+0x14` (u16). `[pool]` is an array of 0x2C each: next u16 `+0`, place `+4`, age 0 to 1 `+0x20`. The rules of cars are at `[0x50A110]`: engine fire `+0x2C`, its sparks `+0x30`, exhaust smoke `+0x34`, backfire `+0x38`, nitro `+0x3C`, its puff `+0x40`. A car's own effects, stepped at `0x1169A0`, burn nitro while byte `+0x92` is set. Sparks: pointers at `0x4D7320`, count `0x4D832C`, age `+4`, life `+8`, place `+0x10`.
- Neon: `0xFA5A0`, thiscall(phase, matrix, room), only for cars whose customisation (`[drawing + 0x2E8]`) has byte `+0x1384`, colour `+0x138C`; phase 0x10 draws it on the road. In it: four tubes' matrices from `+4`, strengths from `+0x184`, colour `+0x1C4`, strength `+0x1D0`.
- Blocks: `[[0x50715C] + 0x1C]` holds all of the city, count `+4`, list `+8`; some places of Tokyo's are never filled and hold garbage, as all do while a city loads. A block with vtable `0x44E79C` has a matrix, axes `+0x20` and place `+0x44`, one with `0x44E73C` stands in the world as it is; phases it is drawn in `+0xF` (2 the ground, 8 the rest), model `+0x10`, whose shapes, ten from `+0x3C`, are 0 until they come from the disc; vtable `+0x10` draws, thiscall(phase). Crossings are of a shared shape and place each part by themselves: what is drawn has its matrix at `0x507BB0`.
- Turning lamps: `0x97250`, called for the light bars of traffic (`0x744BB`; count `+0x65C` of the kind at `[car + 0x128]`) and of full cars with the siren on (`0x11FBF1`, byte `+0x30` of their lamps), and for signs on the road (`0x1C7DDB`, `0x1C9564`).
- Garage: each city has one, a place of the city itself; `tune/garage/garage.garageshared` has where cars stand. Its walls and tubes are props (vtable `0x465DB8`, name of the kind `+0xC`, angle `+0x20`) named `s_prop_garage_`, all with one place and angle; the marks `s_prop_garage_glow_` have the places of the tubes' glows and no direction. The player's car there is drawn as in the streets, with its headlights off; the cars that decorate the shop are not.
- Glows are offered only for what the camera sees. The city's lamps themselves are in its props: part 4 `+0x28` is a table of lists, one for each 40 m cell (`[0x50715C]`: columns `+0x4D4`, rows `+0x4D8`, first ones `+0x4DC`, `+0x4E0`; list 0 has those of no cell). A prop: next `+0x8`, flags `+0xC` (0x80 shown), kind `+0x10` (its lamps, a byte at `+0x97`), vtable `+0x24` thiscall(i) gives a lamp: place `+0`, facing `+0x10`, phase `+0x18`, kind `+0x1C` (colour and strength `+0x60`, bits `+0x80`: 1 blinks, 2 one-way; `+0x82` hangs; size `+0xA4`), flags `+0x22` (4 lit). `light_sources.cpp` reads them there, all around
- A glow is added to the list by `0x95790`, thiscall(glow, layers, flag); its layers, by the shape byte: 1 a star of three streaks (length `+0x70`, width `+0xA8`), 2 a round halo (`+0x74`, metres), 4 and 8 others. The star's length and width are parts of the screen (`0x95BEB`: times the distance and the zoom, less a share that grows up to 100 m), unless byte `+0xA6` says metres. From half of `[0x4B0174]` metres on (300 for cars) a point joins it, sized by `0x95260`. Who adds cars' lamps, traffic's and the race's, is in `0x96770`–`0x98000`.
- Materials: each piece of a car, a person or the city is drawn by an object whose class `0x1BED20` picks by name (`carpaint.shadert`, `car_window.shadert`); vtable `+0x20` draws, called at `0xDD4D8`. Hoods and casings of tail lamps (`0x1B8B09`) and decals (`0x1B74AD`) hold another inside. The garage has classes of its own (`garage_car_*`)
- Windows: a wall and what is behind its glass are one fixed-function draw without a pixel shader. Texture 0 is the facade, whose alpha is 1 where there is glass; texture 1, on coordinates of its own (v10), a picture of the inside. Stage 1 multiplies the picture by TFACTOR, a colour of the block, and stage 2 adds it by that alpha (op 18). One repeat of a picture is a storey high (2.8 to 5 m) and 3 to 4 m wide, with v = 0 at the floor; sheets hold 8 by 8 windows of some 2.5 m, whose pictures are curtains and blinds, not rooms
- Paint's pixel shader: texture with the vinyl over it, times light, then mixed with the reflection by its alpha times v0's, which is a rough Fresnel by c50. Cars' programs take the normal from v2 and the world matrix from c38 to c40, and leave c-96 to c-39 free; people keep bones there
- Vertices, for whoever needs the city's shapes: place v0, normal v2 (packed), colour v3, coordinates v9. Blocks have fixed-function matrices, the identity for what never moves. Cars, wheels and people use vertex shaders, with world, view and projection together in c4 to c7; people add weights v1 and matrix indices v12, times c9.w, into rows of three from c-96.
- What blends say of a surface: ONE and ZERO, or none, is solid; INVSRCALPHA and SRCALPHA too (road, windows, paint: alpha is how much of the reflection under it shows). Many solid things have an alpha test that always passes.
- `0x2BEC60`: city, cars and trains' lamps are done, no glow or haze is. `scene.cpp` sends the lights there.

| Effect | Function | To leave it out |
| :--- | :--- | :--- |
| Glow | `0x43520` | Called at `0x2BECAB`, before the stars and halos of lamps, which take no part in it. Also skipped when `picture_look.cpp` makes its own. Skipped, with the texture stages left plain as it leaves them: draw colour none (`0x2D3A60`), second stage off. Otherwise the garage's frame turns white when haze, smoke and trails are off too |
| Speed blur | `0x463D0` | Skipped, also while `motion_blur.cpp` takes its place |
| Light trails | `0x32220` | Skipped; strength from the speed, `0x2BF080` |
| Light glows | `0x99BB0` | Byte `+0x128` of the list, which then empties without drawing |
| Sun glare | `0x992C0` | Skipped |
| Headlights | `0x3D9D0` | Its linked list `0x4EA730` emptied; left as it is, it would go in circles. `0x3C430` adds one to it: called for the race's cars (`0xFDFE7`, light at the drawing's `+0x2EC`) and the helicopter (`0x1E813C`). `0xFBA90` makes a car's only when its fifth argument says so: `0x2CB63F` for the player, never `0x1FAC08` for a rival |
| Haze | `0x32A40` | Skipped |
| Smoke, sparks | `0x337D0`, `0x382A0` | Skipped |
| Rain | `0x337820` sheets of falling rain, `0x335430` splashes | Skipped |
| Traffic shadows | byte `0x4AFD01` | The game's own switch, always on |
| Flat shadows and depth | `0x7561A`, `0x106E30` | A car's flat shadow, in traffic drawn by the call at `0x7561A`, is a square above the road that writes its depth, which every pass that goes by the road's depth took for a thing of its own. `src/game/car_shadow.cpp` keeps both from writing it |
| Shadow of the race's cars | `0x106E30` | thiscall of the car's model and two, phase 0x400: a flat outline of 7 corners that moves with the car. `src/game/car_shadow.cpp` leaves it out for the cars it gave the soft one |

- Particles are quads of 24-byte vertices (place, colour, uv) of two pictures of 256 x 256. The city's has 8 x 8 parts: 48 and 49 dust, 54 tyre smoke and, in rain, spray, 34 exhaust, 29, 30 and 40 to 43 smoke of broken things, 32 and 33 water, the rest things with a shape (leaves, glass, cans). The cars', `fx_carparticles_4x4`, has 4 x 4: 9, 12 and 13 smoke, 10 drops, the rest flames. Smoke of tyres comes from class vtable `0x46E690`, in the group `[0x536704]` drawn by `0x21E110`; its rules are `tune/effects/*.asbirthrule`. Most others go through `0x138020`, cdecl(frame, angle, x, y, z, width, height, colour).
- `0x337820` is the class of `tune/weather/snow`: in Detroit it draws snowflakes, elsewhere `mcsheetrain`. `0x335430` (`mcRain`, `tune/effects/*_rainy.mcrain`) draws `fx_splash`.
- Cars of a race: part 10 lists groups (`+0xC`, next `+0x18`), each with its drawings (`+0x1C`, next `+0x8`, a car's has vtable `0x454D1C`, drawn by `0xFDC60`). In a drawing: the car at `-4`, the model at `+0x10`, axes across, up and along at `+0x98`, place at `+0xBC`. The car's box, as its neon takes it (`0xFABAE`): from the car `+8`, `+4`, `+0x1C`, `+4`, `+0xC`, lowest corner at `+8` and highest at `+0x14`; it begins above the wheels. At `0x2BEAAE` that pose is the one about to be drawn; the wheels agree with it.
- Wheels of a race's car: its body `[car + 8]` holds them at `+0xD8` to `+0xE4` (front left, rear left, front right, rear right). In a wheel: axes `+0x10` (across, up, along; steered, not spun), place `+0x34`, radius `+0x100`, width `+0x104`, turning `+0x17C` (radians a second, negative forward).
- Traffic is part 5, in lists of the same shape: vtable `0x44D1B4`, axes `+0x24`, place `+0x48`, velocity `+0xC8`, model `+0x128`, whose `+0x270` is how far it reaches from its middle. Trains are part 6: vtable `0x44D230`, axes `+0x40`, place `+0x64`.
- A view of a player is made at the start of the frame, by `0x1DD90`, with its camera and what it sees: `[0x510E1C] + 0x1D8`, 0x214 bytes each, two for each player (`[[0x50715C] + 0x454]` is the one drawn), the camera first, rows of three. `0x9B360` draws with it. At `0x2BEAAE` it is not in use yet, so the camera to come is read there; at `0x2BEFAE` another may be.
- The camera's angle of view passes slowly from one to another as a car starts or ends a slide, and at `0x2BEA5E` the projection is still the last frame's: rays sent by it left the road black. `0x2BEAAE` comes after it is set.
- Viewport `[0x558BB4]`: projection `+0x4`, its own matrix `+0x44`. The camera drawn with is at `0x559860` (rows of four: across, up, back, place), its inverse at `0x559758`, set by `0x2D3DA0` (rows of three) and `0x2D3D70` (of four). The copy at `+0x84` of the viewport is written as another takes its turn (`0x2D5300`), and may be a frame old. The renderers keep depth reversed, 1 minus the console's.

No setting: debris `0x34A40`, window glass `0x40CB0`, explosions `0x3A550`, picture interference from damage `0x336320`.

## 8. What Is Drawn from How Far
- Blocks (parts 2, 3): no distance. A table for each 40 m cell of the camera lists what can be seen from it (`0xA0B60`, used by `0xA1140`); then the frustum and the occluders (`0x1A3440`). No simpler models either.
- Props (part 4): phase 1 of `0x19BF50` walks the cells around the camera up to the longest distance, part `+0x303C` (800 m), and `0x19A730` adds a cell's props. Each kind has `cull_dist` at `+0x9C` (`tune/prop/*.propdata`), halved in split screen (byte `0x510019`), times `0x4B2680` where the fade starts and `0x4B2684` where it ends. Lists of the four views: length `+0x2C`, 512 pointers each at `+0x3C`, fades at `+0x203C` and `+0x283C`.
- Cars of a race (part 10): `0xFDC60` writes four distances to the drawing on every pass (from the model's `+0x386C`, times the zoom, the last three also by how the car faces): 30, 50 and 100 m to change models, 110 m to leave the body out. Its lamps have no such limit, so a rival far away was two red lights and no car.
- Traffic (part 5): `0x73490`, thiscall(view), gives a car's distance: `0x4AFD18` (250 m, more as the camera zooms in), plus the model's negative `DrawDistance`, plus up to 255 by how much it faces the camera. Cars exist within radii set by `0x6A680` (225 m times a scale, about 2.3 at the usual view); its shadow ends at 60 m (`0x4AFD20`). Its wheels end at 75 m (float `0x4AFD1C`, read at `0x746BA` and `0x7332C`): nearer, or hit and rolling, the model list `+0x2B8` is drawn with posed wheels, farther the list `+0x2C8`, the body alone.
- People: up to 50 (10 in split screen, `+0x54` of the population, set at `0x222FA4`) walk the pavements around the player, as far as about 250 m (`0x2273E0` places them, `0x227150` removes them). `0x223A30`, thiscall(person), sorts each by distance into `+0xBC`; past 80 m (`0x4B2F00`, squared) it is 3 and `0x223ED0` does not draw it. `0x4B328C`–`0x4B3298` are the distances at which people react to a car (`0x22C370`).
- The people: `[[0x53891C]]` holds all of it. At `+0x24` what places them (walking `+0x2C`, most `+0x30`, 50 or 10); at `+0x60` what keeps them: 50 made in the city's file `%s_peds` (array `+0x4`, count `+0x8`, 0x190 bytes each), and lists of those that wait (`+0x14`) and walk (`+0x40`). The file's lists have room for 50 and lie in its memory, so the game frees them wrongly when they grow. `src/game/people.cpp` gives them room of their own and more people by `0x227880`, `0x225DD0` and `0x224520`, and takes both back before the city goes (`0x2232B0`).
- A person (0x190 bytes): drawing `+0xC8` (skeleton `+0x38`, animations `+0x40`, sex `+0x48`), player of animations `+0xD8` (record `+0x4`, frame `+0xC`, frames per 1/30 s `+0x10`), matrix `+0xE4` (across, up, ahead, place at `+0x108`), heading `+0x114`, flags `+0x148` (0x10 waiting, 0x40 scripted), sequencer `+0x15C` (idle when `+0x168` is 5). `0x226100`, thiscall(4 arguments), updates the list of those that walk, each by `0x2257B0`, thiscall(5); `0x223C00` takes one away.
- Their animations are records of 16 bytes (clip `+0x4`, number `+0x8`) found by `0x228180`, thiscall(set; number): 0 walk, 2 run, 3 dive (lies at 15, hands and knees 20 to 25, up at 30), 4 idle, 15 slip, 19 squat (down by 36, up from 92 to 120). `0x373150`, thiscall(clip; skeleton, frame), poses; the matrices are ready at `0x2241AA`, inside the draw `0x223ED0`. Skeleton: 22 bones of 0x44 bytes from `[+0x4] + 0x8`, offset from the parent `+0x20`, parent `+0x1C`; world matrices of 0x30 bytes at `+0xC`.
- The disc still has ragdolls the game does not use: `tune/creature/{mped01,fped01,ped}.rag`, read by `0x2155B0` to `0x216400`.
- Pavements: `[0x538934]`, in the four cities: corners `+0x4` (12 bytes), polygons `+0xC` (40 bytes: sides `+0x20`, kind `+0x22`, 0 plain), count `+0x10`. `+0x1C` has 3 bytes for each polygon: people there, and the most, which is 0 for about two thirds of San Diego's.
- Litter lines: `[0x4D6318]`, points `+0x48` (32 bytes), lines `+0x4C` (8 bytes: two points, width), count `+0x2C`. The console only throws particles from them as a car of the race passes; Tokyo has none.
- Lists of props end in, or hold, memory never written (0xCDCDCDCD): `city_parts::Filled` tells.

## 9. Not Yet Mapped
Object matrices, vehicle data in memory, the game's file layer, network session code.

### A player's cameras

- `[0x558814]`: how many players at `+0x28`, each at `+0x8 + i * 4` (`0x2BD910`), its cameras at `+0x54`. In these: the player's own things `+0x4` (its car at `+0x14`), the view `+0xC`, nine cameras from `+0x28`, the number of the one chosen `+0x4C` (0 inside the car, 1 to 4 behind it), the one of pursuits and ends of races `+0x50`, the player `+0x5C`. Updated by `0x2C6300`; `0x2C43B0` looks back.
- The camera at `+0x50` is also that of what happens to the car, reached and left through the view's own camera in 0.7 s: the event is at its `+0x270` (set by `0x2CE310`; -1 none, 4 wheels spinning on the spot, 10 to 12 scenes before and after a race), and is over as the way back begins.
- The view (`camViewCS`): the camera shown `+0x2C`, its own `+0x34`, which goes from the camera at `+0x98` to the one at `+0x9C`.
- A camera: matrix `+0xC` (rows of three), the same pushed out of a wall `+0x3C` when `+0x78` is not 0, height of the view in degrees `+0x84`, the point of the car it looks at `+0xDC`, what it takes for a wall `+0x244` and `+0x248`. Those behind the car are `camTrackCS`, `0x2CF760` each frame.
- The car: controls `+0x4` (port, 16 bits, at `+0xA`; throttle `+0xC`, reverse `+0x10`), body `+0x8` (metres a second at `+0xB0`), itself for a search `+0x1C`.
- Search for a wall: `[[0x5580F0]] + 0x58`, thiscall(ends, hit, but, what, -1, too); the hit is 0x2C bytes, 0 before, its place at `+0x4` and which way it faces at `+0x10`. `what` 0x100 finds the ground and the walls of buildings (`src/game/city_rays.cpp`)
- The right stick is free in the game's first layout. In the pause menu the game has a turning camera of its own.
