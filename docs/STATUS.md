# Port Status

Measured on 2026-12-24: Ryzen 7 5700X3D, RTX 5070, Windows 11, 1280x720 window, scripted input (`MC3_INPUT`).

## Verified

Where this list says Tokyo in rain, or Tokyo in Arcade, it may have been San Diego: the scripted way in opens the city the game offers
first, which on 2026-12-25 was San Diego.

- Intro movies, title screen, creating and loading a profile, main menu, buying a car, garage (viewing and managing vehicles).
- Start of the first career race in San Diego (up to about 13 s), the city in Tokyo Challenge, and the city in Arcade.
- System Link over Windows loopback: two instances discovered and joined one Cruise lobby, entered San Diego and exited
  cleanly on D3D12, D3D11 and Vulkan. The stationary host saw the guest's car drive away. The pavement effects now read the current city instead of
  stalling on data left over from the front end. See [Multiplayer](MULTIPLAYER.md) for the test steps.
- System Link direct discovery and gameplay with explicit local IPv4 bindings on two loopback addresses. Both UDP ports also
  bound to a local Radmin adapter. The Radmin test used one PC.
- Multiplayer, two copies on one computer, each with a save of its own: a career from a new save, where the first races open for both
  after the first car; ten races in a row and the way back to the city, both ending with code 0; the start of a career race with the
  same varied rivals on both sides.
- Multiplayer, two copies on one computer with different saves (D3D11, both exit with code 0):
  - a race that only the guest's career has: listed and flashed at by both, and started by both, with the host helping;
  - in a circuit, 100 s of driving: the same rivals, from the same places, along the same way on both sides, and the same four over
    the line on both. A player who finished after them did not win; the finish of the players was forced by a test;
  - the host silent for 13 s: after 10 the guest's game drove the rivals on, and gave them back when the host was heard again;
  - rivals drawn for levels from 0 to 200: faster and varied cars as the level rises. In a career race and in an arcade one they
    are drawn for the average of the two players' cars, in the latter anew when the guest comes into the lobby;
  - traffic hit by either player is thrown for both; the host going back to the menus while the guest drives on for 15 s.
- Multiplayer, two copies on one computer with different saves (D3D11, all with code 0), protocol `MCP7`:
  - a rival whom only the host's save has met drives about on both sides, in the same place; a plain race of the guest's save shows
    for the host;
  - the guest flashes at him: "Meet Vanessa at the race!" on both, and the room is asked only as the guest reaches the start (put there
    by a test). Accepted, it is his race, with him and four more, for both. The way back to the city, a second challenge, and
    Restart Race all stay in the career;
  - one who leads: he drives to his race with the guest behind, and the room is asked there. Left behind, he is free again on both sides;
  - a no: he is free again, and the player who stands on the start is not asked for again;
  - the list of rivals changes while both drive: a notice, and the city loads again with each car where it was;
  - Capture the Flag and Paint with three rivals, the same on both sides. The game itself offers none in Tag;
  - no lent race in the saves' files afterwards.
- F9's profiler on the three renderers, driving in San Diego, and under the F10 panel. Its card's figures on Direct3D 12 with all
  ray tracing and DLSS.
- The garage's limits, on and off: 25-inch rims and 12 inches lower bought, kept, and driven in the city; camber and spacing kept
  after confirming; the Spacing icon.
- The Sound pages of the launcher and of F10, a controller's button changed in the launcher, the special move's box in the controls
  screen, and Close the Game from the game's Options and from F10.
- Multiplayer, two copies on one computer with the same save, reviewed on 2026-12-30 (D3D11, both exit with code 0):
  - the same 48 traffic cars in both copies, in the city and in a race, whichever of the two drives them;
  - a street garage in San Diego: the door opens, driving in loads the garage, and leaving it puts the car in front of the
    door again while the other player goes on undisturbed;
  - a career race proposed in the panel and accepted with LB + A: both start together, with the three rivals that the same
    race has alone; ending it takes both back to where they were;
  - the prize ($600 in Freeway Haul) and the races it unlocks reach both saves. The finish itself was forced by a test
    switch, since a script cannot drive a whole race;
  - players in purple on the small map and on the city's, rivals in blue as without a network.
- D3D12, D3D11 and Vulkan draw the same race with no visible difference in the pictures.
- Correct speed: the race clock advances 4.0 s for every 4 real seconds.
- People walk at 1.1 m/s at 30 fps, 60 fps and with no limit (some 200 fps); they did 2.1 at 60 and 6.5 with no limit. The menus' camera takes the same
  3.0 s from wall to wall at the three.
- Frame rates of 30, 60, 75 and 120: 5.0 s of game in 5.0 s real, and after 5 s of full throttle the car is within 2.7 m of the
  same place (about 0.1 s of driving, and the runs are not captured at the same instant). 60 on the three renderers, in San Diego,
  Tokyo and Arcade.
- Sound: the Windows meter shows a signal coming out of the game. Nobody has judged its quality by ear.
- 5 minutes in Tokyo without a crash, with a clean exit. The car stood still after hitting a wall, so this shows
  stability, not coverage of the map.
- People move their limbs: the starter girl on the three renderers, pedestrians in San Diego and Tokyo.
- Menus run at the speed they were drawn for: 15 pictures a second in the Flash menus. The original code makes them run at half
  speed, since it advances 1/60 s per frame and asks for 30 frames a second; Console Timing keeps that. Turned on and off in the
  pause menu: 30 fps with 5.0 s of game in 5.0 s, then 75 fps with the same.
- A paused game keeps its frame rate with Realistic Smoke on: Light and Colour open for 25 s in San Diego stays at 4 ms a frame with a limit of 60 fps, and at
  some 124 fps with none. It rose from 5 to 38 ms in the same time, as every puff of the exhaust was taken for a new one in every picture of the pause.
- Options > PC Options in the main menu and in the pause menu, in five languages: its pages, going back with B, changing the frame
  rate, MSAA, the renderer and the pause in the background, and `settings.toml` written each time. Opening it does not stall.
- The controls screen, from PC Options and in place of the game's controller screen, on the three renderers, in five languages, in
  4:3, 5:3 and 21:9 windows. With scripted input: binding keys and the left mouse button, trading two controller buttons,
  cancelling, restoring the defaults, the list of a stick, the way to the game's presets and back, a click on a box (window
  messages), and driving after a restart with the mouse button and with A and B traded.
- The same screen on the building of the main menu, in San Diego and in Tokyo: the camera's way there and back, the wall hidden
  behind what is drawn, the presets, and picking and clicking a box, with the pointer given to ImGui by a test.
- The main menu's texts at the picture's own sharpness, the game's menus and the controls screen, on the walls of San Diego and
  Tokyo and after coming back from a city; the three renderers agree. A race takes as long per frame as without it.
- Keyboard bindings with letters, Shift, F5, the numeric pad and punctuation.
- Keys in place of the controller's buttons in the prompts, with scripted input: title screen, menus, garage, map, race editor and
  its help, in five languages, and the HUD's blue box, on the three renderers. They follow the bindings, mouse buttons included, and
  the buttons come back as soon as the controller is used. A race takes as long per frame as with the original pictures.
- Gradual steering with the keyboard: 0.3 at once, all the way in about 0.25 s, back in 0.12 s. Both ways of steering in a race.
- The language, chosen in the General page and used from the next start: menus in German, Spanish, French and Italian, and 10 s of driving in German at the correct speed.
- Brazilian Portuguese: 3,682 of the 4,688 different texts, the others being names of people, races, songs and parts, and texts
  of the PlayStation. Seen: title, a new profile and its keyboard, main menu, options, controls screen, garage, buying a car, map,
  race editor and its help with keys and with buttons, loading and pause screens, the notices of a race, and the subtitles of the
  first two movies, on by default in a new profile. Menus on Vulkan, the map on Direct3D 11. English and Spanish are as before.
- Ultrawide at 21:9 and 32:9: title, main menu, race, pause and options, map, garage, race editor and its help, loading and legal
  screens, the controls screen; 21:9 on the three renderers. The picture is as before at 16:9, at 16:10 and with `ultrawide = false`.
- Fill window: 1280x768 and a 2560x1440 window that Windows had cut to 2560x1146, in the main menu, race, pause, map and garage, without
  bars; resized while driving on D3D12, on D3D11 with MSAA 4x and in rain on Vulkan. Loading screens keep 16:9. With
  `fill_window = false` the bars are back. The row is read in Portuguese and French, changes and is saved.
- The blue notice hides whole and touches the side at 16:9, 21:9 and 32:9, and is where the console has it with `notice_at_edge = false`.
- Race display: sharper gauges, map, time and position at 1280x720 and 1920x1080; its shape kept at 21:9 and in a window resized while
  driving to 976x759 and 1084x721; sizes 60 and 150, margin 10, gauges or time and position hidden; km/h on the dial, its picture
  ready in the first frame. A race on the three renderers. With its settings off it looks as before. In Tokyo at 1920x1080 a frame takes
  4.0 ms of the processor with all on and 3.9 ms with all off. The page is read in the six languages.
- The bars at both sides, the small map's ring and north mark and the speedometer's rim have smooth edges at 1920x1080 on the three
  renderers, on Direct3D 12 with DLSS too. The bar of damage runs inside the rim after a crash and, by forcing the damage, half full;
  the needle rests on 0. With `display_sharp = false` and miles the game's own pictures are back, whose bar stands off the ring.
- The free camera with a car on air suspension, parked for 36 s after driving and braking: it stays behind the car.
- The free camera on two wheels, by the game's own control, and high in the air, by a push given to the car: the mouse turns it behind
  the car all the way, and with Stunt Cameras the game's views are back. A motorcycle's wheelies and a real ramp were not driven.
- Crowns of trees from 40 m to the end of the view are full, at 7.6 ms a frame where the sparse ones took 7.7.
- The maps' streets against the pavements in the city's files, at 291 to 1,088 places a city: the original's are 6.8 m (San Diego), 7.0
  (Atlanta), 9.3 (Detroit) and 14.5 m (Tokyo) beside, in the middle case, and 2.0, 0.9, 2.4 and 2.5 m with `map_aligned`. Seen in the game in San Diego and Tokyo.
- Typing on the cheat codes' screen, by window messages to a test copy: letters, backspace, and Enter, which gives the same "Invalid Code"
  as Accept with the controller. The prompts show Enter and Esc. With `keyboard_typing = false` letters do nothing there.
- The twelve settings of PC Options > Effects, in the pause menu: each row changes the picture at once, all off and on again and then
  driving. All off in Tokyo, San Diego, the main menu, the garage, in rain and at 21:9; a race on the three renderers. The page
  was read in English, German, French and Spanish.
- Car detail: at a race's start, once the rivals are more than 110 m ahead, only their lamps are left at 100%, as on the console; at 300%
  and 400% the cars are there. At 400% a frame takes up to about 1 ms more while the five rivals are near.
- Sharp car lamps: rivals driving away at a race's start and San Diego's traffic, beside the console's glow: two lamps on each car, still lit
  far down the street. Brake lamps, tail lamps and headlights were seen; indicators and the night of Atlanta, Detroit and Tokyo not.
- Pedestrian distance: standing in San Diego, 4 people are drawn at 100% and 22 at 400%, the farthest at 250 m; in Tokyo 9 and
  10. About 0.3 to 0.9 ms more of processor's time per frame.
- Draw distance: at 400% the poles, traffic lights and signs that were missing far down a street are there, up to 1,464 objects in
  Tokyo where the console's distance finds 221. Standing in San Diego, D3D12, processor's time per frame: 2.9 ms at 100%, 3.6 ms at
  200%, 4.4 ms at 400%; driving in Tokyo at 400% on the three renderers and at 21:9, 75 fps. The row changes it at once, read in the five languages.
- Wheels of the traffic: standing at the same spot in San Diego, cars far down the street are bodies with dark arches at 100%, as on the
  console, and have their wheels at 300%.
- Surfaces (relief, detail, puddles): standing and driving in San Diego and Tokyo, dry and in rain, and a race's start, with MSAA 4x; rain on
  the three renderers and, on Direct3D 12, with all ray tracing and with DLSS. A still scene does not flicker. Rows read in Portuguese in the
  game and the launcher. San Diego at 2560x1440 with MSAA 4x: 75 fps with and without, an RTX 5070 48% busy instead of 45%.
- Window depth: along the shops and offices of downtown San Diego, at a race's start by a liquor store, and in a street of Tokyo, beside the console's
  look, and downtown on the three renderers; frames, doors and posters pass before what is inside. At 200% resolution at 1080p on an RTX 5070, standing
  downtown, a frame takes 12.9 to 13.7 ms without and 12.6 to 13.8 with it: too little to tell. Row read in Portuguese and English.
- Passing showers: with the weather held by `MC3_SHOWER` and with its clock sped up, in San Diego (cloudy, rainy and clear), Atlanta and Tokyo: first drops as spots, patches as it dries, puddles, cars, rain and the volume of its sound follow. D3D11, Vulkan and D3D12 with DLSS. Frame times on and off are the same within the noise. Not checked: how it sounds, a whole shower at its real pace, and two computers in one room.
- Dirt goes as a race starts again from the pause menu: from full to none on all six cars. The start of a career race from the streets was not played.
- Details of cars: discs after a real stop from about 80 km/h and held hot by `MC3_WEAR`, dirt held at 0.6 and 1, hot air behind the pipes of a car that stands, marks of a car that spins on the spot; San Diego, Atlanta in rain, Tokyo; D3D11, Vulkan, D3D12 with DLSS and all ray tracing. Frame times on and off are the same within the noise. Not checked: dirt gathered over a real long drive, marks and discs in a race against rivals, cars with other exhausts than those of the test car, two computers in a room.
- Sun and moon shadows without ray tracing: palms, lamp posts and road signs of San Diego and the cherry and round trees of Tokyo beside the picture without and beside the ray traced one, where they fall in the same places with the same shapes; Detroit driven through; on Direct3D 11, Vulkan and Direct3D 12 with DLSS. The cost at Tokyo's start is within the noise of 0.3 ms. Trees' shadows do not sway, and they reach some 110 m ahead. Seen in a race too, but not with rivals beside the car
- People in those shadows: by the moon in San Diego, on the pavement and on the wall behind them, bent as they stand, on D3D11.
- Movement of people for FSR 3, DLSS and the motion blur, limb by limb, and the mask of rain, spray and smoke: both seen painted over the picture on Direct3D 12, then rain, a burnout and people with each of the two, and the blur on Vulkan and Direct3D 11. Not checked: trails as the eye sees them in motion.
- Smoke Shadows: the car turning on itself in San Diego at midnight and dusk and in Tokyo at midnight, on and off, on Direct3D 11, Vulkan and Direct3D 12 with and without ray tracing. In that smoke a frame takes 7.6 ms with them and 7.1 without at 1080p on an RTX 5070; with no smoke near they cost nothing. Not checked: rain's spray by itself, and the row read in the game's menu.
- Ray tracing on Vulkan: all five effects in rain at midnight in San Diego and Tokyo beside the same places on Direct3D 12; driving in both, a race with five rivals, and MSAA changed every two seconds, under Khronos' validation layer (1.4.370, with its checks of synchronization in San Diego): no errors. Standing in San Diego with many people at 1080p on an RTX 5070, a frame takes 10.0 ms with all of them and 8.1 without; on Direct3D 12 8.3 and 5.8. Not tried: cards of AMD and Intel, and one without ray queries.
- Light and Colour in the garage and the main menu: each colour style against the original on D3D11.
- City on cars without ray tracing: the car from all sides in Tokyo at midnight and in San Diego and Detroit at dusk, beside the picture without and, from one side, beside the ray traced one; driven through Tokyo, San Diego and Atlanta in rain; a race in San Diego; with Car Paint and Car Shine off, with Car Reflections off, and in the garage, which it leaves alone; on Direct3D 11, Vulkan and Direct3D 12 with DLSS. The cost at Tokyo's start is within the noise of 0.4 ms. What no picture has shown yet is guessed, other cars and people are not reflected, and small things are too fine for it. Not checked: how it looks in motion to the eye, reflections of a tunnel's ceiling
- Living signs: shops of San Diego from up close beside the picture without, on Direct3D 11, Vulkan and Direct3D 12 with DLSS and all ray tracing, and in rain; the start places of Atlanta, Detroit and Tokyo; a sign that blinks with its light on the ceiling, one that stutters and one half dead. 0.4 ms at Tokyo's start, within the noise. Not seen: every street of the cities, where a sign that is not in the table looks as on the console; signs in ray traced reflections, which do not shine there; whether two computers see a sign blink at the same time.
- Real depth: walls and streets of San Diego, Detroit, Atlanta and Tokyo beside the picture without, potholes dry and in rain; driven through Detroit with DLSS; on Direct3D 11 and Vulkan. With it and without, a frame at Tokyo's start takes the RTX 5070 the same 5.7 ms.
- Realistic water: San Diego's bay and Tokyo's bay and canal at dawn, dusk, midnight and in rain, Detroit's river at dusk; with ray tracing; Tokyo's bay and canal on Vulkan and the bay on Direct3D 11; beside the game's own, which stays as it was with the option off. For its cost see the beach below.
- The open sea of San Diego from a road beside it, at dawn, dusk and midnight: waves to the horizon, on Direct3D 12 (also with all ray tracing and DLSS), Direct3D 11 and Vulkan.
- San Diego's beach at dawn, dusk and midnight, on the three renderers and with ray tracing: the waves are worked out in every frame (they move 16.7 ms on in each at 60 fps, where the game changes one of 30 pictures), run up the sand and back with no edge between foam and sea and leave it wet, with ray tracing and DLSS too, and the sea fades into the sky at the horizon, also in rain and seen from 25 m up. With the camera full of sea at 1080p our water costs 1.3 ms. Seen in single pictures, not in motion.
- Both in the Surfaces and Street page of the pause menu, in English and French.
- Worn asphalt: standing in San Diego at dawn, midnight and in rain, from the street and from above, beside the picture without; in Atlanta, Detroit and
  Tokyo; driving off with the game's camera. Direct3D 11 and Vulkan show the same cracks in the same places, Direct3D 12 with DLSS too. Looking along a
  street at 1080p with DLSS on an RTX 5070 a frame takes 8.0 to 8.3 ms with it and 8.4 to 9.4 without, at 200% resolution 23.0 and 23.4: too little to
  tell. Row read in Portuguese and English.
- Clouds: standing in San Diego at dawn, midnight and dusk, clear and cloudy, and in rain, looking four ways; in Tokyo at midnight, and in a race; Direct3D 11
  and Vulkan as Direct3D 12. At 3840x2160 with MSAA 4x on an RTX 5070, looking up at a cloudy sky, a frame takes 5.9 ms without and 6.55 with them.
- Sun, moon, their light and beams: standing in San Diego at dawn, midnight and dusk, clear, cloudy and in rain, in its downtown and from above, and in Tokyo
  clear; driving at dawn beside the picture without; Direct3D 12 with and without ray traced shadows, 11, and Vulkan at dusk; the garage stays as it was. The
  shadows with and without rays fall in the same places. At 3840x2160 on an RTX 5070, standing downtown with ray traced shadows, a frame takes 15.4 ms without
  the three and 17.3 with them; at 1080p with DLSS too little to tell. Rows read in Portuguese in the game, texts of the launcher not looked at.
- Rays and beams of the sun and moon that stand over the city: the camera turned in place over San Diego's roofs and in a street, at midnight and dusk, clear, cloudy
  and in rain, each effect alone and against neither. The same ray passes the same tower at four angles, the light out of the picture; the shadow a building
  leaves in the air at dusk is there with the sun behind the camera. Direct3D 11 and Vulkan show them as Direct3D 12. A frame takes the same 17.2 ms with rays and
  without, with all ray tracing and DLSS at 1080p.
- Shadows of buildings out of the picture: in San Diego's yard of tanks at midnight, the camera turned about a fixed place, the shadow of the tank behind it
  stays, with ray traced shadows on Direct3D 12 and without them on 12 and Vulkan. Direct3D 11 looked at downtown at dusk only. Two things were wrong: most turned blocks
  were looked for far from where they stand, so rays missed them, and buildings drawn with an alpha test were left out of the city's shadows.
- The same on San Diego's square, from the player's own capture: 628 of its 5636 blocks were in a second list that was never read. The camera turned about that place
  with and without ray traced shadows, and one place each in Atlanta and Detroit with them and in Tokyo with and without; Direct3D 12. Ultra runs as fast as before.
- Rain has the light of the place and no longer that of the tail lamps ahead: standing and driving in San Diego at midnight and dusk and in Tokyo. It leans less at low speed.
- Rain does not fall under what covers a place: under San Diego's elevated road, against the same view with the cover left out, and in open streets on the three
  renderers. Drops, splashes, rings in puddles and drops on the lens stop there; cars and the ground stay wet. Also under the
  parking house over a street of San Diego, whose blocks the game draws as if they had holes, driving through on D3D12.
- Water on cars: uneven drops of many sizes that shade as lenses, come and go, and trails that run down and lean back with speed: seen near, from the usual camera,
  standing, at 80 km/h, in a race, and on the three renderers. 7.5 ms a frame with and without it, near the car. Splashes do not show on the race's cars; on the ground they
  are a thin torn sheet, small drops thrown around it and a faint ring, seen close up in the headlights on the three renderers.
- Low mist in San Diego (the sunken motorway, the bay, downtown) at dawn, dusk and midnight, clear, cloudy, and driving; on the moat of Tokyo's castle
  at midnight; the three renderers alike. At a clear midnight in San Diego, a fixed camera and a headlight placed from a capture reproduced
  the bright patch with light beams and manhole steam disabled. After the change, Direct3D 12, Direct3D 11 and Vulkan show a softer
  headlight glow and the mist still picks up the street lamps.
- Stars, the city's far lamps and towns on the horizon: San Diego at midnight from the street, from above and driving, at dusk and dawn, Tokyo at midnight; the
  three renderers alike. Over the city at midnight a frame takes 18.0 to 19.2 ms with and without.
- Grass on the lawns and verges of San Diego at dawn, dusk and midnight and in rain, on the three renderers. It bends with the wind; pressed down and pulled along by a
  car was seen with a made-up one, in a test build. On a lawn a frame takes 4.0 to 4.1 ms with it and 3.9 to 4.0 without. No lawn was found in Tokyo.
- Cars and people out of the picture, for rays and for the shadows of sun and moon: counted, not seen in a picture. Behind the camera in San Diego and in a race
  with five rivals, 8 to 78 draws of cars and up to 38 people a frame reach the shadows, none before. On an RTX 5070 at 1080p with 200% of the people a frame takes the
  same 8 ms with all rays, and 6.1 ms against 6.0 with the shadows alone. Races on the three renderers look as before.
- Trees with real crowns: up close, at 10 to 60 m and with the camera flying by, in San Diego, Atlanta, Detroit and Tokyo at dawn, midnight and dusk on Direct3D 12 with ray
  tracing, San Diego also with DLSS, and on Direct3D 11 and Vulkan. The big woods around Tokyo's palace keep the game's own cards, which are dense already.
- Neon: a lowered car that has one, bought in play, standing in San Diego at midnight on Direct3D 12, with and without ray traced shadows.
- Life in the street: steam and its manholes, litter on the ground, and people, in San Diego at dawn and midnight, clear, cloudy and in rain, in Tokyo clear
  and cloudy, and in a race with five rivals; Direct3D 11 and Vulkan as Direct3D 12 in rain. Leaves fly up behind the player's car as it starts (up to 43 at once,
  1.4 m high, in a test with more of them on the road), and trees move with the row on and not with it off. Where the console has 50 people around the car, 93
  are there at 200%. San Diego to the garage, and to the menus and back, without an error. At 1080p with DLSS and ray tracing on an RTX 5070, on a computer busy with other
  work, frames take 11 to 14 ms with and without: too little to tell. Rows read in Portuguese in the game and the launcher.
- Lightning: strikes in San Diego at dawn, midnight and dusk held at one strength, on sky, street, walls and cars, and strikes going off by themselves. Rows of both
  read in Portuguese in the game and the launcher.
- Light of nitro, sparks, neon and light bars: a car in San Diego and in a race, standing, driving and scraping along a wall, beside the picture without; Direct3D 11
  and Vulkan as Direct3D 12. Only the sparks came from play: the cars of the test save have no nitro nor neon and no police showed up, so a test build held the
  nitro open, gave the car a neon and put a light bar on the traffic, through the game's own drawing of each. Switched on and off every 2 s in one run at
  1080p on an RTX 5070, with the nitro burning, frames differ by less than 1%. Row read in Portuguese in the game and the launcher.
- Car paint and lights on cars: standing seen from behind and from the side, and driving, in San Diego and Tokyo, dry and in rain, and a
  race's start, beside the console's look, with MSAA 4x; on the three renderers, with all ray tracing and DLSS, and without HDR lighting.
  Rows read in Portuguese in the game and the launcher. San Diego on an RTX 5070 with no frame limit, MSAA 4x, all else on: a frame takes
  6.8 ms instead of 6.6 at 1920x1080, 7.2 instead of 6.6 at 133% of it. Split screen and replays were not looked at. The camera
  turned around a still car changes nothing of its light, and its roof is lit only near lamps.
- Light and colour: a race's start, driving in San Diego and rain in Tokyo, with MSAA 4x; rain on the three renderers, with FSR 3 and
  with DLSS; a race at 21:9. The four styles, HDR and the glow were changed one after the other over one standing scene. Rows read in
  Portuguese in the game and the launcher. San Diego at 2560x1440 with MSAA 4x, all off and all on: 75 fps in both, an RTX 5070 as busy with
  it (44%) as without (46%), and about 320 MB more on the card.
- Soft car shadow, on and off: San Diego, Tokyo, rain at 21:9, the garage (which keeps its own), three cameras, driving over kerbs,
  and a race against five cars on the three renderers, D3D11 with MSAA 4x. The row changes it at once. Processor's time per frame,
  standing, D3D11 with MSAA 4x: 3.9 to 4.4 ms with it and without. A jump and a car on its side were only imitated, by moving the
  box the shadow is made from.
- Ambient occlusion: San Diego and Tokyo with it and without, rain at 21:9, a race against five cars on D3D12, on D3D11 with
  MSAA 4x and on Vulkan. The row changes it at once, read in English and Portuguese, and the choice is saved. Standing in San Diego, D3D12 at
  2560x1440 with MSAA 4x: 75 fps and the same processor's time with it and without; an RTX 5070 goes from 12% to 16% busy.
- Sharp reflections: Tokyo in rain and dry, standing and driving, San Diego, rain at 21:9 with the bumper camera, a race against
  five cars on D3D12, on D3D11 with MSAA 4x and on Vulkan. The row changes it at once, read in Portuguese, and the choice is saved.
  Standing in rain, D3D12 at 2560x1440 with MSAA 4x: 75 fps, the same processor's time, an RTX 5070 from 18% to 21% busy.
- Dynamic lights: Tokyo in rain and dry, rain at 21:9, San Diego, and a race against five cars on D3D12, on D3D11 with MSAA 4x and
  on Vulkan. The strength of each lamp was followed frame by frame: what still changes at once are cuts of the camera and, it
  seems, lamps already out of the picture. The row changes it at once, read in Portuguese and German, and the choice is saved.
  Racing at 2560x1440 with MSAA 4x: 75 fps, the same processor's time, an RTX 5070 from 21% to 29% busy.
- Headlight shadows: the same paused moment of a race with and without them on D3D12, on D3D11 with MSAA 4x and on Vulkan (they
  fall on the road, the wall and the cars beside), San Diego, Tokyo dry, and in rain at 21:9. The row is read in the six languages,
  and the choice is saved. Racing at 2560x1440 with MSAA 4x, two copies at once: 75 fps in both, an RTX 5070 from about 31% to 36% busy.
- Street lamp shadows: the same paused moment with and without them in Tokyo, dry and in rain, on D3D12, and at the start of a race on
  D3D11 with MSAA 4x; driving in San Diego, in a race, and in rain at 21:9 on Vulkan. The Lighting page is read in English, Portuguese,
  French and Spanish; the row changes at once and is saved. Paused by street lamps in rain at 2560x1440 with MSAA 4x, two copies at
  once: 75 fps and the same processor's time in both, an RTX 5070 from about 31% to 37% busy.
- Shadows as the picture moves: their pattern shifted by some pixels in four paused scenes changes at most 0.04% of the pixels by more
  than 6 levels of 255, on the thin edges.
- Distance fog: San Diego, Tokyo dry on D3D12, a race on D3D11 with MSAA 4x, rain at 21:9 on Vulkan. The row is read in Portuguese,
  French and German, changes at once and is saved. In rain at 2560x1440 with MSAA 4x, two copies at once: 75 fps and an RTX 5070 32%
  busy, with it and without.
- Bounced light, from the picture and ray traced, beside none: standing and driving in Tokyo, a race's start and the garage on D3D12 with
  MSAA 4x; from the picture on D3D11 and Vulkan and without HDR lighting; ray traced with all other ray tracing and DLSS. The rows are read
  in Portuguese, in the game and in the launcher. In Tokyo with 200% resolution at 1080p, where the card is the limit, one copy at a time in
  turns: 12.1 ms a frame without, 14.0 from the picture, 14.1 to 14.3 ray traced on an RTX 5070.
- Bounced light gathered over frames: the light alone, filmed in a slow drive through San Diego, Atlanta and Tokyo at midnight, jumps from
  picture to picture two thirds less than before, and its blotches are gone; whole pictures in the three cities with all ray tracing, and in
  Tokyo on D3D12, D3D11 and Vulkan from the picture.
- Ray traced shadows with lamps that shine all around, which were dark before: walls, water and a ship in San Diego beside the same without.
- HDR white level, peak and highlights: with HDR10 output forced on a common display on D3D12 and D3D11, white at 20 nits, peak at 80 and 40
  and highlights at 0 and 100% end at 21, 79 and 40 nits. The rows are read in Portuguese, Spanish and Italian in the launcher.
- Light beams: with and without them in San Diego, in rain and on a clear night, a race, with dynamic lights off, on D3D12, D3D11
  and Vulkan with MSAA 4x, and with ray tracing and DLSS. The rows are read in Portuguese, in the game and in the launcher. In rain at
  1080p with MSAA 4x and 133% resolution, one copy at a time in turns: a frame takes 6.7 to 7.3 ms without and 7.4 to 7.5 ms with them
  on an RTX 5070.
- Beam shadows, from the picture and ray traced: in San Diego's rain and at a race's start. In the finished picture the difference is small; a
  temporary build that drew only the light taken away showed it behind poles, walls and cars, where it belongs.
- Rain drops, splashes, rings in puddles, wet cars, and the smoke of tyres, dust and spray with volume: standing, wheels spinning on the
  spot and driving in San Diego's rain on D3D12, D3D11 and Vulkan with MSAA 4x, and with all ray tracing and DLSS; wheels spinning and the car
  turning on itself in Tokyo and a race's start, dry, on D3D12. All of them off, the rain and the spray look as on the console. The garage
  is as before. Smoke comes up and fades away slowly and can be seen through, second by second in Tokyo and after a race's start. The rows of Effects are read in Portuguese in the game. In rain with 200% resolution at 1080p, where the card is the limit, one
  copy at a time in turns, on an RTX 5070: standing, 11.6 ms a frame without the five and 12.2 with them, 11.8 and 12.5 with ray traced
  shadows; in the thick smoke of spinning wheels, 13.0 without and 15.5 with them.
- Tyre smoke that stays behind the wheels, dry: the car turning on itself and wheels spinning on the spot in San Diego on D3D11, on Vulkan and
  on D3D12 with all ray tracing and DLSS; bends at 80 to 100 km/h with and without the handbrake in San Diego, and a race's start. On the console a bend leaves
  next to none. In the smoke of a car turning on itself, at 200% resolution at 1080p on an RTX 5070, a frame takes 14.9 ms without and 17.4 with it.
- Motion blur: from the side at 60 and 30 fps on D3D12, where the city runs off sideways, the car stays sharp and its wheels blur around their
  axles, with no stripe under the tyres; the same with all ray tracing and DLSS, on rivals' SUVs and on a Hummer; rain on D3D11 and D3D12, a replay on
  Vulkan. Off, the picture is as before.
- Car paint in the garage: the player's car turning in the career's garage in San Diego, with and without it, on D3D12, also with all ray tracing
  and DLSS; with it on D3D11 and Vulkan.
- Reflections of cars in the road as the camera moves, frame by frame at a race's start (150 frames) with all ray tracing and motion blur, with DLSS,
  with FSR 3 and with neither, on D3D12: whole and smooth, where they had teeth and stripes. The race's start on D3D11 and Vulkan. A single
  frame smeared by motion blur, as the camera of the introduction jumps, no longer comes.
- The reflection of a pale car in traffic, in Tokyo's evening with all ray tracing: no longer a white block below it, while those of its lamps, of signs and of coloured cars stay.
- Cars seen from above without the discs the console paints on them for each lamp: standing in San Diego at night with all ray tracing and DLSS, with
  **Lights on Cars** and without it.
- Traffic without the light square around it, in Tokyo's evening with all ray tracing and DLSS: a temporary build that changed between the game's way and
  ours a few times a second showed the square beside the same car only in the game's way.
- Replay focus and lens drops: a whole replay on D3D12 and on Vulkan; standing and driving in San Diego's rain on D3D12 and D3D11. The page Lens and
  Rain is read whole in Portuguese, German and French in the game and in Portuguese in the launcher.At 200% resolution at 1080p on an RTX 5070, driving in rain, a frame takes 18.0 to 18.2 ms without
  the three and 19.2 to 19.3 with them; in a replay the focus adds some 2 to 3.5 ms, roughly, as two replays never show the same.
- Replays run to their end. Before, with frames of any length, one ended by itself after half a second, as the car no longer came out at the same place.
- Soft car reflections: a paused car by a building in Tokyo on D3D12, where the building's windows made a pattern of stripes in the
  paint that is gone with it, and one standing in San Diego; a race on D3D11 with MSAA 4x, rain at 21:9 on Vulkan, driving at 2560x1440. The row is read in
  Portuguese and French, changes and is saved. How it looks in motion is for the player to judge.
- Controllers simulated by a driver, one at a time: an Xbox 360 pad, a DualShock 4 and one no database knows, with a hat as its D-pad. Each goes
  from the title screen to the city by its own buttons, accelerates and steers there. The unknown one works from its first press, and after
  a restart with the buttons recorded in the setup; that one's Back, Skip, Cancel and Done. The DualShock 4 in the launcher.
- Button pictures, sharp (the white and the black button with LB and RB, read in a test text of a menu) and as on a PlayStation controller, beside the console's: the menus on the walls, the garage, the city's map and a
  race's introduction, on Direct3D 12, Direct3D 11 and Vulkan. The blue notice's button was checked outside the game, with SELECT, SHARE and
  CREATE. A race takes as long per frame as with the console's pictures.
- The game's letters in HD, beside the console's: legal screen, menus on the walls and over the city, the city's map and the race's display,
  with texts in Portuguese, French, German and Italian; the same on Direct3D 12, Direct3D 11 and Vulkan, at 75 fps. Switching the option while
  playing, and the launcher's Original profile, which turns it and the sharp buttons off.
- The menus' pictures in HD, beside the console's: the logo, the garage with its makes, the city's map, a race's count and the loading screens,
  whose two halves meet without a seam; seen on the three renderers. A race takes as long per frame, and has the same pauses, without them.
  The brands in the shops, the rewards and the films' covers were only seen outside the game.
- Texture packs, with two made of 1023 textures at four times their size and 171 at twice: installed from `.zip` and folder, by dropping them on
  the launcher; ordered, turned off, removed to the recycle bin. The order shows in the game. San Diego, Tokyo and a race hold 75 fps with
  them, with frame times as without; about 1.5 GB more of video memory. The three renderers; a limit of 48 MB, where unused ones are
  let go; a picture added to an installed pack while playing. Refused with a message: a cut or damaged `.zip`, one that is not a
  `.zip`, one without a texture of this game. A `.zip` whose names point outside its folder writes nothing there.
- A pack made for PCSX2, 12 GB and 19954 pictures, used from its own folder: San Diego and a race with sharper signs, walls and cars than
  the console's, at 75 fps, on the three renderers; the menus. DXT5, and DXT3, BC7 and PNG with the PS2's half alpha. A copy of it takes only what the
  game has, 1.2 GB. Two pictures per texture in its folders: the one in `replacements` is used.
- Folders of add-ons: one more, one on a drive that is out, whose packs stay in the list; new packs into the folder marked; packs taken off
  the list, whose files stay.
- Songs of the player's, with tones made for it: MP3, OGG, WAV and FLAC, in one channel and two, at 44.1, 48 and 96 kHz, each at its pitch and length.
  In San Diego: a choice for each folder in Options > Audio > Music, one song after the other, and among the game's own with Music set to All, 250
  at once; title and artist as for the game's, in Portuguese and English. The tones were found in the sound the game sends out, without gaps.
  Damaged and empty files are skipped. With the option off only the game's songs play in All. 75 fps.
- The launcher's Music section: songs and folders dropped on it, copied or used from where they are; a song or a folder turned off; a copy removed,
  a folder taken off the list. A folder without songs is taken for textures.
- A picture added to the texture pack while the game runs, in place of the logo, and the logo in HD again once it is removed.
- The option for them: it changes live, for all or the photographs alone, and the Original profile turns
  it off. The movies' white letters are no longer cut off flat at their sides, seen on the pause menu, the map and the garage.
- The legal screen again after half a minute at the title screen: as clear as the first time, and the opening movie after it too.
- The legal screen, with the logo and the black bands opaque: its fade now ends however soon the game has loaded. Seen at 16:10 and
  21:9 on D3D12, and on D3D11.
- Headlights on the road, pavement and grass as on walls: San Diego, Tokyo dry and in rain, the start of a race against five cars; with
  ray tracing and DLSS, and without either on D3D11 and Vulkan. Compared in one still scene with the light alone.
- Ray traced ambient occlusion against the one without, in one still scene with the occlusion alone: the foot of walls, doorways and
  awnings are as dark or darker, with DLSS and without. Driving with all rays and DLSS at 1280x768: 75 fps.
- A build from scratch in a separate folder.
- The free camera, with a scripted stick and mouse: it stays where it is left while the car stands, comes back in about a second as it
  moves, turns while accelerating, stops at the highest and lowest place, keeps out of the car beside a wall, and gives way to the look
  back, to a change of camera and to the pause menu. In a race too, and on the three renderers at 75 fps. Off, the stick does nothing.
- Fine scratches and lit dents: a car damaged all over by a test (`MC3_HURT`), and a little, in San Diego on D3D12, D3D11 and Vulkan, plain and with
  a vinyl put on by a temporary test, which stays whole under them; on, off, and with F8 there and back, when the game's own scratched picture comes and goes. In
  a race and in Tokyo from crashes of the run. A frame takes 6.6 to 7.5 ms with them and without. Rows read in Portuguese in the game and the launcher.
- Broken glass: windscreen, side and rear windows of a car broken by the same test, close and from the camera of a race, on D3D12, D3D11 and Vulkan;
  standing and driving under lamps, dry and in rain, on, off, and with F8 there and back; two cars, an Eclipse and a Jetta, the latter in a race. With a window
  across the picture a frame takes about 0.5 ms longer. Rows read in Portuguese in the game and the launcher.
- People who fall: hit in San Diego at some 20, 50 and 80 km/h on D3D12 in sequences of pictures: thrown, sliding, lying, and getting up from their face and
  from their back; stopped by a building's wall. Those with time to do so still jump aside.
- The free camera down to the road, closer to the car where the road stops it.
- F8: the console's picture and back on the three renderers, with the settings file keeping the player's values.
- Shadows of buildings that go out of view stay while driving with ray traced shadows; the same drive in San Diego went from 45 to 59 fps to
  66 to 93, with other copies running at once. Before, they went out after about half a minute and the frame rate fell with them.
- The garage shows the player's money from the start above 60 fps. The marks of tournaments are hidden by the buildings before them.
- A race against five cars with ray tracing and DLSS holds a 75 Hz screen: 99% of the frames under 14 ms.
- Ray traced shadows on a car seen from above, with a lamp's light grazing its roof: no dots.
- The launcher, with scripted clicks and window messages: its pages in Portuguese, German and at Windows' scale of 125% and 150%; each row
  of Screen, Quality, Race Display and System changes its line in `settings.toml`; the profiles and the way back to one's own settings;
  a first start, which takes the profile for the card and the language of Windows; binding a key; the arrows, Page Down and Enter; no
  game in `assets`; the download of DLSS, whose file is the one the build uses, with its progress. Playing from it with Original, Light
  and Ultra, and driving.
- The launcher's notice of DLSS on an RTX 5070: at the first start of all and with settings from before, not at the next start, not with
  DLSS there; turned down; taken, with the real download, after which FSR 3 gives way to DLSS. Read in Portuguese, English and German.
  Not seen: a card without DLSS, where the condition is the one that hides the download button.
- Profiles of one's own in the launcher: made, opened again after a restart, copied, deleted after the question, and first in the row.
  The settings changed by hand before there were any become one.
- The pictures of the Race Display page, each option at two values; the controls page with the keyboard and with the controller.
- Full screen with F11 and Alt+Enter by window messages, there and back to the same window on Direct3D 12, there on
  Direct3D 11 and Vulkan; and the launcher's.
- The overlay's two levels with F9 on Direct3D 12, and by its setting on Direct3D 11 and Vulkan.
- The overlay's profiler in Portuguese, German and English in San Diego; the update window and its fault, and what the launcher says of the game's code
  that is still to be built, in German, French and Portuguese; a whole build from the launcher in Portuguese, to the button that plays.
- The wheels' camber menu of the garage in German, French, Spanish and Portuguese.
- From the city to the garage with all ray tracing: nine times with nothing gone wrong, where one in two had crashed.
- The mouse in the game's menus, with scripted moves, clicks and wheel: from the title screen by the profile and the main menu to Camera
  Options with nothing else; the pause menu down to PC Options and back, both halves of a value, the question before the garage, the
  garage's pictures, the controls screen on the wall, and the pause menu at 21:9. On the three renderers. Off, nothing answers it.
- Quick Menus, with scripted presses 0.1 s apart: six times down and A at once, by the controller and by keys, on a building and in the pause
  menu: six rows, and the sixth is chosen, 0.6 s after the first press (the console's pace, still there with the option off, takes three of the
  six). The mouse goes from row 6 to row 2 and picks there in a frame, and three notches of the wheel are three rows.
- The menus' own keys: Enter, Esc and W A S D from the title screen to a career, in Options, PC Options, the controls screen, the codes
  (where they write), the question before the garage and the garage, on the city's map with Page Up and Down for the city, and in a race's
  pause menu. Esc opens and closes that one, held or not, and W drives on at once.
- The mouse on San Diego's map, with scripted moves and clicks at 16:9, 4:3, 21:9 and 32:9: a mark is chosen as it is pointed at, a click
  opens its question, and Yes sets it as the destination, also after answering by keys; No, the right button and the words Back and OK; the
  wheel and the words at the top change the city, closed ones included; the tutorials' arrows and their question. Off with the option.
- Scripted driving in San Diego with Ctrl held and C used to switch to first person kept the driving cursor state. The map and pause menu
  requested the visible cursor, and closing them requested the hidden cursor again. The same states were recorded with mouse look and menu
  mouse input disabled.

### Mods and save packs
- Mods replace the game's files: one with all of `tune/` (15,848 files) starts a career, 662 of them read from the mod; a car's body and parts are read too.
- The Skyline with its six stock parts from the PS2 version, on San Diego's street, looks the same as with the Xbox's. The 105 parts that both consoles have
  match by vertices, texture coordinates and triangles; 106 convert in under 0.3 s.
- Whole cars of the PS2 version: all 282 files of the disc convert, with the same textures and 99% of the vertices of the Xbox's; the Eclipse looks the same in
  the city and in the garage, and rivals race and crash with them. All 7,915 car files of three mods convert; three of those cars were driven in a race (SLF450X, 400R, M8).
- Menus of the PS2 version: all 756 of the disc and the 988 of the VIP convert; garage, main menu and race display with all of the disc's converted look the same as the Xbox's own.
- Engines of the PS2 version: 217 of the disc's 227 banks convert. Next to the Xbox's own the same sounds last as long (ratio 1.000) and are as loud (median 0.03 dB apart); the engine of
  the SLF450X was seen playing in a recorded race. How they sound has not been judged by ear.
- The VIP as a whole (4,634 files made, 6,057 repeat the disc, none failed, about 20 s once): logo, garage, shop, new profile, race; its Jiotto Caspita with its own engine, driven in the Jetta's place.
  Two mods with texts at once. Mods' cars on D3D12, D3D11 and Vulkan. The same files come out with the game as a disc image.
- Not seen: riders and brakes from mods, the VIP's rims and exhausts chosen by name in the shop, its cars won in the career, a long session with it.
- Scripts and models of mods (`docs/MODDING.md`): the example's giant walks with bones, glows, casts shadows and throws cars and people on D3D12 (ray tracing), D3D11 and
  Vulkan; a script that calls the whole interface finds no fault (46 checks); a car climbs a ramp of a model's own triangles and jumps, and a platform lifts a car 5 m and
  carries it along; saving a script starts it again, also in the pause; objects go when the city is left. Refused: files outside the mod, compiled code, the game's memory
  without `memory = true`, a script without an end, and more than 256 MB. Frame time at 1280x720 on an RTX 5070, unlimited: 7.9 ms without scripts, 7.7 ms with one that
  does nothing (the two differ by less than one run from another), 8.5 to 9.3 ms with the giant. Also seen: a party of two on one computer with a script on, sharing traffic.
- Not seen: mods' scripts in Atlanta, Detroit and Tokyo, in a race, in split screen, and on a modest computer. How their sounds are heard has not been judged by ear.
- In the launcher, in English and Portuguese: hostile zips (drive letters, `..`, roots) write nothing outside, broken and empty ones say so, names with accents work, a pack
  of saves with another game's in it imports ours only, copies ask before they replace, and what is deleted or replaced goes to the Recycle Bin.

### Linux

Seen on 2027-01-01 in Ubuntu 22.04 under WSL 2, on X11, with a graphics card simulated by the processor (llvmpipe).
- The package unpacked in an empty folder: the launcher compiles the game in 2 min 30 s with its own compiler (16 threads) and the game plays from it.
- The launcher's pages, profiles, covers, full screen and back, with the mouse; the progress of the compiling.
- The game from extracted files on a disk that tells capital letters apart, and from the `.iso`: movie, menus, career, the city, a race with five rivals, crashes,
  smoke, the F9 overlay and the F10 panel, with the same pictures as on Windows. Every effect but ray tracing on, without a message of Vulkan's validation layer.
- The example mod: its key, its giant and its crate.
- Multiplayer: found, joined and driving in the city together, two copies on one computer and two network namespaces on a LAN with broadcasts, as ordinary users;
  and one on the higher ports with one on the ports of Windows.
- FSR 3 and its frame generation at 2X and 1.5X, driving in San Diego: pictures looked at, frames and those made between them, and no message of Vulkan's validation
  layer. Without an NVIDIA card DLSS gives way to FSR 3, also with its two libraries there. The launcher's code gets both from NVIDIA and finds their
  SHA-256 right. The launcher's HDR rows. None of it on a real graphics card.
- An update put over the files in use, with saves and settings kept, and started again. Sound reaches PulseAudio. A kill signal closes the game and the launcher cleanly.

## Performance

| Situation | FPS | Work per frame (median) | 99% |
| --- | --- | --- | --- |
| Menus | 60.00 | 2.4 to 3.5 ms | 5 to 7 ms |
| Race, three renderers | 60.00 | 3.2 to 3.4 ms | 6 to 7 ms |
| Race, D3D12, no vsync | 120.00 | 3.0 ms | 5 to 6 ms |
| Tokyo, 75 to 300 s | 30.00 | 1.7 to 3.3 ms | 4 to 6 ms |
| City at 21:9, three renderers | 75.00 | 3.9 to 5.8 ms | 8 to 16 ms |
| City at 32:9, D3D12 | 75.00 | 4.5 ms | 8 ms |

The last two were measured with four copies running at once. The budget is 16.7 ms at 60 fps.

What a frame costs since 1.0.3's round on speed, driving in San Diego at 1920x1080 on Direct3D 12 with no limit (RTX 5070, Ryzen 7
5700X3D):

| Profile | FPS before | FPS now | GPU before | GPU now |
| --- | --- | --- | --- | --- |
| Original | 286 | 290 | 0.77 to 0.79 ms | 0.42 to 0.55 ms |
| Light | 272 | 315 | 0.82 ms | 0.45 ms |
| Complete | 160 | 160 | 5.3 ms | 5.3 to 5.7 ms |
| Ultra, in rain | 119 | 153 | 4.6 ms | 3.7 ms |

- The game's glow went from 0.36 to 0.02 ms of the GPU with the same picture: its sum differs from the original's in no pixel down and in
  0.06% of them across, by one level. A race beside the build before: means within 1 level of 255 everywhere.
- Hitches with the Complete profile, from the second start on: the first frame of the menus went from 3.3 s to 0.1 s, the first of the city
  from 1.8 s to less than 22 ms. Of the first start alone some remain, as the shaders of the game's own programs are compiled: with `shaders.bin` beside the executable
  the longest went from 3.3 to 1.3 s in the menus and from 1.7 to 0.8 s as the city opens. Ultra at 60
  fps in San Diego for 40 s: no frame above 22 ms after the city's first ones.
- Frame generation with FSR 3, Direct3D 12 at 1920x1080, by the times its pictures are shown: 40 fps become 80, one every 12.5 ms with a
  spread of 1 ms; 60 become 120 for a minute with a spread of 1 ms; Ultra with no limit goes from 150 to 289. With the graphics card
  overloaded on purpose (four times the resolution, 99% busy) 20 become 39, a spread of 1.5 ms. The pictures it makes, looked at alone in
  the city at speed, keep the display and number plates sharp; what comes into view at the edges is blurred. With DLSS, FSR 3 and none. On,
  off, a change of renderer, of resolution and of the window's size while driving, under Direct3D's validation without errors. Automatic
  rests at the monitor's 75 Hz with the same frame times as with the option off.
  The player's car from its side at 25 and 50 fps of the game's own: whole in the pictures made, with no second bumper and no torn puddles;
  at 25, a thin piece of road right behind a tyre still has the neon of another place.
  Its levels, built from AMD's source: 60 fps of the game become 90 at 1.5X (one every 11.1 ms, spread of 1 to 1.4 ms), 120 at 2X, 180 at 3X
  and 240 at 4X (one every 4.2 ms, spread of 1 to 1.5 ms), changed while driving. The pictures of 1.5X, 3X and 4X looked at alone, and 1.5X and
  4X under Direct3D's validation without errors. DLSS was asked for 4X and took it, but makes nothing without the window's focus, as in these runs.
- Frame generation with DLSS, Direct3D 12 at 1920x1080 on an RTX 5070: 60 fps become 120 with NVIDIA's released libraries, and with their
  development build, which works without the window's focus, 40 become 80 and 60 become 240 at 4X. Its pictures looked at alone in the city:
  the display and number plates sharp. With DLSS upscaling and without; off, on, to FSR 3 and back, a change of renderer and of the window's
  size while driving, without errors of Direct3D's validation; coming back to Direct3D 12 from another renderer it takes 4 to 5 s to start
  again. Automatic rests at the monitor's 75 Hz. The launcher gets the six libraries, 6 MB, equal to those of NVIDIA's archive; its rows
  read in Spanish, there and in the game. Not checked: an RTX 40, how the delay feels, split screen, replays and the garage.
- FSR 3, DLSS and their frame generation with Vulkan, at 1600x900 on an RTX 5070: FSR 3 at 1.5X and 3X and DLSS at 2X, 4X and 6X (60 fps
  become 240 and 360), the pictures made looked at alone in the city; the window made larger, smaller, minimised and brought back while
  driving. Without a cap, upscaled by DLSS, Vulkan gives about 155 fps and Direct3D 12 about 143 in the same place. Khronos's validation with
  synchronization has nothing against FSR 3 while driving; with DLSS's generation, looked at in the menus only, it names hazards inside
  NVIDIA's own commands.
- With FSR 3 and DLSS on, 300 pictures in a row while driving, on Vulkan and Direct3D 12: no wall goes dark in one of each 18 any more.
- The outline of the player's car that FSR 3's frame generation left on the road: gone in the pictures made on Direct3D 12 and Vulkan,
  straight on at 30 and 50 fps of the game's own, also in a crash seen from above. DLSS's on Vulkan show none either. It costs the graphics
  card less than 0.1 ms.
- After it, a race with Original and with Complete on the three renderers: the same picture, and Original's clock at 60 fps goes 9.9 s in 10.
  Two texture packs, one of 4684 images, which now arrive over several frames: whole in the menus and the city.
- Not measured: integrated graphics cards and cards of AMD and Intel, a monitor with HDR on, and how the delay feels.

- Low mist at a clear midnight in San Diego, one copy at a time on Direct3D 12 at 1280x720 without a frame cap or vsync. In the
  fixed view, two-second frame medians after loading were 3.66 to 3.76 ms with mist and 3.69 to 4.08 ms without it.
- Trees with real crowns, flying past eight to nine trees in San Diego at 1920x1080 on Direct3D 12 with all effects and ray tracing: median 6.1 to 6.3 ms a frame without
  them, 6.9 to 7.1 ms with them. A tree is made on a thread of its own, 3 ms for one and up to 20 ms for a group, and has the game's cards until then.
- Upscaling. Direct3D 12: FSR 1, FSR 3 and DLSS, driving in Tokyo, resizing the window meanwhile; FSR 3 also in a race and at 21:9,
  DLSS also in a race and in rain. FSR 1 on Direct3D 11 with MSAA 4x and on Vulkan. The method and the renderer change at once from the
  menu; without Direct3D 12, FSR 3 and DLSS become FSR 1. Rows read in English and Portuguese. Paused in San Diego at 2560x1440
  without MSAA, four copies at once, 75 fps in all, how busy each keeps an RTX 5070: off 31%, FSR 1 21%, FSR 3 23%, DLSS 28% at
  Quality; DLSS 25% at Performance. The first time a city shows, FSR 3 takes about a second longer to load.
- Ray tracing (shadows, occlusion, wet road, cars), Direct3D 12 on an RTX 5070. What rays see was compared with the picture in San
  Diego and Tokyo: they agree but for the edges of leaves. Each effect on and off in the same paused scene, in rain, dry, and at the
  start of a race; all four driving in rain, with MSAA 4x, with FSR 3 and with DLSS, and resizing the window meanwhile. The renderer
  changed at once to Direct3D 11, Vulkan and back; Direct3D 11 ignores the settings and hides the rows. The rows are read in the six
  languages, change at once and are saved. A race at 2560x1440 with all four holds 75 fps, with about 0.4 ms more of processor's
  time per frame and 425 MB more on the graphics card. Stopped in rain at
  2560x1440, two copies at once, 75 fps in both and an RTX 5070 about as busy with it (46%) as without (47%), as it takes the place of
  other effects; the two had not stopped at the same spot.
- A configure from scratch downloads both libraries and checks them; the executable also builds with both left out.

## Not Verified

- The Linux version on a real computer: speed, any real graphics card and its driver, DLSS and its frame generation, ray tracing, HDR, Wayland, the Steam Deck, sound by ear, real controllers, keyboard
  and mouse, the dialogs to choose files, the trash, and distributions other than Ubuntu 22.04. Linux and Windows players together over a network.
- HDR output on a display with HDR on: how its white level, peak and highlights look, and all of it on Vulkan.
- Real depth and water in motion by eye: single pictures show no tears, but not whether something shimmers between frames. Both with a texture pack on. Any water of Atlanta: none was found near its start.
- Exporting saves and choosing files for a mod or a pack: Windows' own dialogs. The mods and saves pages in Spanish, French, German and Italian.
- Mods made by others for the Xbox version, and a modded car in the garage, in damage, and in multiplayer with players who do not have it.
- A real mouse in the game's menus: how it feels, the map of the other cities, long lists that scroll, the car lists and shops of the garage, the race editor, the online
  menus, and the menus of Atlanta, Detroit and Tokyo.
- Full screen on a second monitor, and with HDR.
- The launcher with a real mouse, keyboard and controller, dragged between monitors, on a computer without DLSS, FSR 3 or ray tracing, and
  its texts in French, Italian and Spanish on every page. The download of DLSS over a slow or broken connection, and cancelled.
- Side-by-side comparison with an Xbox or an emulator. Fidelity was judged from the port's own pictures.
- People who fall: on Direct3D 11 and Vulkan, hit by traffic or rivals, run over again while they lie, and in split screen.
- The new default keys pressed by a hand, E at the start of an event above all.
- Broken glass on trucks, motorcycles and the cars of rivals up close, and with a texture pack that has a picture of its own for it.
- A repair of a car with fine scratches, in the garage or in a race, and those of rivals seen up close.
- The free camera with a real mouse, how fast it feels, and in split screen. The Windows cursor while driving, switching cameras,
  or opening a menu still needs a physical mouse check.
- A physical DualSense, DualShock or generic controller, its rumble, by Bluetooth, and two at once.
- The letters in HD in the shops and the race editor, and with a render scale above the screen's resolution. The pictures in HD in the
  shops, the race editor, the online menus and the game modes' pick-ups.
- The button signs of the French, Spanish and Italian triggers in the game, and the three pictures of buttons the HUD keeps upside down.
- Physical keyboard, mouse and controller. The test with real keys was void: the game's window never came to the foreground.
- Typing with a real keyboard, Esc with one, and names of profiles, plates and races, which use the same on-screen keyboard.
- The race display in split screen, on the large map, with police and in the career's races; the speed in km/h against the distance
  covered; the maps of Atlanta and Detroit, corrected by the same measure but not seen in the game.
- How gradual steering feels; its speeds were chosen by calculation.
- Key prompts in the online lobbies, the tutorials and split screen, whose texts have the same signs.
- A complete race, Atlanta and Detroit, motorcycles, police, the customization shop, replays, race editor, split screen.
- Multiplayer between two real computers since the rivals' and traffic's movement was made smoother, and the crash of the traffic's
  list on two of them. How hits on shared traffic feel there, and rivals of a career's series at the players' level.
- The free camera while hydraulics are dancing: the side camera is refused, but no scripted run has used them. A series against one rival of the city from its first race to its last, and Next Race, in a room.
- The game's volumes by ear; the special move given to another button on a real controller; the Spacing icon on cars other than the
  Mitsubishi Eclipse; a car on the largest wheels and at its lowest over a long drive.
- The profiler's figures on graphics cards other than an RTX 5070.
- Multiplayer between two real computers (LAN, direct IP, virtual LAN), with more than two players, and with different saves.
  A race driven to its end, its results screen, tournaments, a new car shown to the others, the garage from the pause menu in a
  network game, players with different versions, and cities other than San Diego.
- Xbox Live. Playing from the ISO. Sessions of hours. Other GPUs.
- Frame rates other than 30 over a long race, with police, in replays, or over the network. Tyre marks, which are counted in
  frames, were not compared.
- Changing the monitor, display mode or resolution from the game's own menu: they apply at once. PC Options in Atlanta, Detroit
  and Tokyo, where the wall it is written on is another; the controls screen on the walls of Atlanta and Detroit, and a real
  mouse on it.
- Voices, movies and saved games in the game's languages other than English.
- Most of the Portuguese on its screens: results, customization, tuning, career messages, online, split screen. A long
  text may not fit its place there. The subtitles were timed for English and are cut where the original cuts them.
- Ultrawide in a full screen of that shape, in replays, cutscenes, results, the customization shop and split screen.
- Effects off in the career's races, split screen, replays; sparks and traffic shadows were not compared side by
  side. What they save on a modest graphics card: here only the processor's time per frame was measured, and it hardly changes.
- Surfaces in split screen, replays, Atlanta and Detroit, with FSR 1 and FSR 3, on a modest graphics card, and the rows in languages other than
  Portuguese.
- Light and colour in split screen, replays, Atlanta and Detroit, with FSR 1, on a monitor in HDR, on a modest graphics card, and its rows in
  languages other than Portuguese.
- Draw distance in split screen (its lists keep the console's length there), in Atlanta and Detroit, and in the career's races.
- Soft car shadow in a real jump, on its roof or side, with motorcycles, in split screen, replays.
- Ambient occlusion in split screen, replays, in Atlanta and Detroit, and what it costs a modest graphics card.
- Sharp reflections in replays, in Atlanta and Detroit, on steep streets, and on a modest graphics card.
- Soft car reflections in split screen, replays, and on a modest graphics card.
- Upscaling in split screen (made to use FSR 1 there), replays, the garage, Atlanta and Detroit; how it looks in long play, FSR 3
  on AMD and Intel cards, and what it gains on a modest graphics card, the one it is for.
- Rain, wet cars and smoke in split screen, replays, in Atlanta, in Detroit's snow, with FSR, in a long race, with dust off the road, and on a modest
  graphics card, and their rows in English, Spanish and Italian. How they look in motion is for the player to judge.
- Car paint in the garages of the other cities, and while a car is bought, changed or painted.
- Window depth in Atlanta and Detroit, whose pictures are all taken for shops, in split screen, replays and rain, with upscaling and ray tracing. Whether
  it looks true in motion is for the player to judge.
- Life in the street in Atlanta and Detroit, in split screen, replays, a long race and on a modest graphics card; litter raised by the traffic was only measured, not
  seen. How trees, steam and litter look in motion, and rays from the sky in play, are for the player to judge.
- Grass under a real car that drives over it, in Atlanta and Detroit, in split screen, replays and on a modest graphics card.
- The race's display redrawn in split screen, where the bar of damage is left as the game's.
- Trees with real crowns in split screen or replays, in a long race and on a modest graphics card.
- Low mist, stars and far lamps in Atlanta and Detroit, in rain, split screen, replays and on a modest graphics card.
- Clouds and lightning in Atlanta and Detroit, in split screen, replays, on a modest graphics card, with upscaling and ray tracing, and lightning on Direct3D 11 and
  Vulkan. How they look in motion is for the player to judge.
- Sun, moon and their light in Atlanta and Detroit, which the test save has not opened, in split screen, replays, a long race, and on a modest graphics card.
  How they look in motion is for the player to judge.
- Light of nitro, neon and light bars on cars that have them, in a chase by the police, in split screen and replays, and that of an engine on fire. How they look in
  motion is for the player to judge.
- The pause menu closed by itself in one test with no frame limit, some seconds into the city; nine later runs kept it open. Cause not known.
- One of some 25 runs of the port on 2026-12-26 died 18 s after it opened, in Windows' own `dxilconv.dll`, which Direct3D 12 turns shaders with. It did not
  come again, eight runs up to the menu included, and its cause is not known.
- Motion blur, replay focus and lens drops with motorcycles, in split screen, in Tokyo, Atlanta and Detroit, and on a modest graphics card; the replay of a
  long race, one with **Console Timing**, and the menu page in English, Spanish and Italian. How they look in motion is for the player to judge.
- Distance fog, light beams and their shadows, bounced light, shadows of headlights and street lamps, and dynamic lights, in split screen, replays, in Atlanta and Detroit, and on a modest graphics card.
- Ray tracing in split screen, replays, Atlanta and Detroit, on AMD and Intel cards, and how it looks in motion and in long play.
- MSAA, HDR and high resolutions with this game.
- The player's songs by ear and with real music, for a long time, in Atlanta, Detroit, Tokyo and online, in thousands, and from a slow or external
  drive (they are read four seconds ahead). AAC, WMA and Opus files are not read.
- Texture packs in Atlanta, Detroit and Tokyo by day, a pack for PCSX2 other than the one tried, packs on a slow or external drive, on a card with little memory of its own, and the launcher's windows for choosing a file or a folder.

## Known Limitations
- Linux: no HDR output on X11, nor in the Steam Deck's game mode. DLSS needs NVIDIA's own driver.
- Mods of the PS2 version: of the sounds only the engines are converted, and not those of choppers; cheats (`.pnach`) change the PS2's program and do nothing here. Of two mods that change the
  parts of all vehicles, only the first one's count. A mod with races of its own (VIP) needs a new profile: the game calls the old ones damaged, and they are back without the mod.
- Scripts of mods: what they do is seen only on the computer that runs them; the camera goes through their objects; a car of traffic they made has no driver once pushed.
- A mod whose game files are replaced is read as the port starts: changing it needs a restart.
- Headlights and street lamps cast shadows only of what is on the screen: a car out of view, or the hidden side of one in view, does not stop
  the light. Of street lamps, the six nearest do, up to 45 m, and only those with a cone of light: the game does not tell round and
  wall lamps from those of signs. Signs and tail lamps cast none. Dynamic lights reach what is on the screen,
  up to 130 m, from the 40 lamps that matter most. Traffic behind the camera, which the game does not draw, lights nothing.
- Sharp reflections show only what is on the screen: a sign above its edge leaves the road as it goes out of view, where the
  console's streaks go on. With ray traced road reflections what stands near the road is reflected out of the picture too: a puddle looked down at
  in San Diego shows a roof and a lamp post that the picture does not. Split screen has none, as on the console, which draws no road reflections there.

- Ray tracing knows blocks, lamp posts, cars and people near the camera also out of view, cars and people up to 60 m, for the shadows of sun and moon
  without it up to 35 m. Cars and people seen only by a ray are drawn dark, without the light
  of the place. On a card with little memory left it stays off, and the log says so.
- Rain knows the bridges and roofs that the city has as shapes, in cells of about 1.3 m: it may stop a little before or after the edge of a roof. In Tokyo only
  open streets were looked at, Atlanta and Detroit not at all. It still falls for the first moments of a city, until all of it is known.
- A car that slides on grass leaves the smoke of a road: what is under its wheels is not looked at. In rain, wheels throw up only the spray the game makes.
- FSR 3 and DLSS know how the city, cars, traffic, trains and people move, not what the wind sways. Smoke, rain and sparks have no movement of their own: there the last frames count for less, so that they are a little less smooth.
- Menus are laid out for the shape the window has as the game starts. In one resized later, or between 4:3 and 16:9, they are
  stretched with the picture; the city is not, nor the race's display unless `display_keep_shape = false`. A window narrower than 4:3, or over a quarter wider than at the start, gets bars.
- The notice of a song and the menu write what the game's fonts can: a letter outside the Latin ones is a question mark there.
- In Tokyo's rain the game sometimes asks for more memory than the console has (`contiguous allocation ... failed` in the log, up to four
  times as the city loads). It goes on without; nothing missing was seen.
- The runtime does not reproduce 4 of the sound processor's effect blocks (`dsound: ... not reproduced` in the log).
- In Portuguese the voices and the words painted in pictures stay in English: the map's NAV SYSTEM, PRESS in the blue notice,
  LOADING, the gauges of the garage.
- The statistics of Xbox Live give speeds in miles per hour, whatever the display shows.
- `tools/dave.py`: one unknown character (code 48) in 6 names of three cutscenes.

## SDK Fixes (`sdk/`, base in `sdk/UPSTREAM_COMMIT`)

| Problem | Cause | Files |
| --- | --- | --- |
| Invisible vehicles | Shaders destroyed too early: references were not counted and device fields not written | `runtime/xdk/d3d8.cpp` |
| White shape around cars | Signed blends (`ADDSIGNED`, `REVSUBTRACTSIGNED`) unknown; now drawn in two passes | `runtime/xdk/d3d8.cpp`, `runtime/gpu/` |
| People without skeletal animation | The library's copy of the vertex constants was not kept, so state blocks set the bone index scale to 0 | `runtime/xdk/d3d8.cpp`, `xdk/5849/signatures.toml` |
| Game at twice its speed | Presentation interval of two blanks ignored | `runtime/xdk/d3d8.cpp`, `runtime/app/main.cpp` |
| Crash at the start at 32:9 | The runtime's 4 MB vertex ring no longer fitted beside the wider surfaces in the console's 64 MB | `runtime/xdk/d3d8.cpp` |
| Rare crash at the start on a busy computer | Threads had no process, whose quantum the network thread sets as it starts. The game suspends that thread at once, so it seldom got there | `runtime/kernel/threads.cpp` |
| Network failed to start | Version returned by `WSAStartup` | `runtime/xdk/xnet.cpp` |

Also `XBE_VERBOSE`, `XBE_PERF` and `XBE_CAPTURE_INPUTS`. On the game side: a hook on the sound counter in `config/game.toml` and the file position
query in `src/game/files.cpp`. The complete patch list is in `.claude/knowledge/runtime-patches.md`.
