---
name: port-testing
description: How to run the port with scripted input, take pictures, measure frame times, and compare renderers. Use to verify any change in behavior, picture, or speed, and before claiming that something works.
---

# Skill: Testing the Port

## 1. Scripted Input
`MC3_INPUT="second:control[:duration] ..."`, seconds counted from the first pad poll, 0.15 s by default. Controls are the ids of `src/input/controls.cpp`: `start`, `back`, `a`, `b`, `x`, `y`, `black`, `white`, `dpad_up|down|left|right`, `left_trigger`, `right_trigger`, `left_thumb`, `right_thumb`, `left_stick_left|right|up|down`, `right_stick_*`. `key_<name>` presses a key of the keyboard instead (`key_w`, `key_num5`, `key_mouse_left`, names in `src/input/key_names.cpp`), for bindings. `type_<letters>` writes letters on a text screen, as a real keyboard would; `key_enter` does not accept there, for the window's own messages do that. **An unknown id is ignored silently.** Pictures count from the launch, about 2 s ahead of the input.

`city+5:look_900_-300:1` moves the mouse 900 counts to the right and 300 down in a second (the camera, src/input/look.cpp), past Windows and the pointer.

The launcher is skipped with `MC3_INPUT` set. `MC3_LAUNCHER="2:200,34 4:640,430:hover 6:play"` scripts it: clicks and pointing at places of its 1180x720 layout, seconds from its opening, `3:144:dpi` for a monitor of 150%; `MC3_INPUT` then goes on in the game. Its pages at y 34: Home 155, Graphics 230, Race Display 304, Controls 380, System 474 (Portuguese). A copy without `nvngx_dlss.dll` shows the notice of DLSS over them once: `launcher_dlss_told = true` in its settings leaves it out.

The prompts show keys or buttons by the device of the last press, so a path made of `key_` steps shows keys: Enter for `start`, Space for `a`, Ctrl for `b`, Tab for `back` with the default bindings; in the menus Enter is `a`, Escape `b` and W A S D the arrows. One harmless `key_` step at the end of a controller path switches too.

Known-good paths (60 fps, save "Player 1" in `out/build/release/hdd`):
- **Start from `tools/paths.ps1`** (`$mainmenu`, `$career`, `$arcade`, `$rain`, `$tokyo`, `$race`): the city about 15 s after the launch alone, up to 27 s with three copies at once. Then add steps from the city on: `city+3:x`
- They are made of rules, `@41:start` or `@25:dpad_down,dpad_right,a`: what to press whenever the menu's screen of that number is in front. The log names each screen as it comes (`script: screen 28`). 41 title, 40 and 37 profiles, 20 main menu, 28 career and Tokyo, 25 to 27 arcade
- A script with a rule, a `menu+` or a `city+` step leaves out the movies and the legal screen and **hurries** until the city is there: each frame is 1/30 s of the game, as fast as they come, and the script's clock goes by frames. Loading a profile takes real time, though, so paths below that count seconds in the menus need `MC3_HURRY=0`, or a `menu+` step to sign in replaced by the rules
- The rain that changes: `MC3_SHOWER="0.7 0.3 1"` holds how hard it falls, how wet the ground is and whether it is getting so (1) or drying (0); `MC3_SHOWER="at 7100 14"` starts its clock there, 14 times as fast (a shower on a cloudy night).
- The view: `MC3_CITY=1` has any city open, by its number (0 San Diego, 1 Atlanta, 2 Detroit, 3 Tokyo) whatever the save allows, `MC3_SKY="1 2"` sets hour and weather, `MC3_LOOK="yaw,pitch,up,back,side;..."` the camera, two seconds for each (with `@` at the end, `yaw,pitch,x,y,z@` is a place in the city, and `@speed` moves on from it), from `MC3_LOOK_AT` seconds after the city is there (`src/game/test_views.h`). `MC3_HURT="1.6 2"` has the player's car dented and scratched all over from two seconds after the city is there; the game keeps half of each
- To the main menu, at about 36 s: `3:start 5:start 7:start 10:start 13:a 17:a 21:a 25:start 28:a 31:a 34:a`
- First career race, driving from 59 s: append `37:a 40:a 43:a 46:a 49:b 51:a 52:start 54:a 55:start 57:b 59:right_trigger:30`
- Tokyo Challenge, in the city at about 62 s: append `38:dpad_down 41:a 45:a 49:a 53:a 57:a 61:a`
- Arcade, in the city at about 62 s: append `38:dpad_down 39:dpad_down 41:a 45:a 49:a 53:a 57:a 61:a`
- Options in the main menu, at about 47 s: append `38:dpad_down:0.1` to `43:dpad_down:0.1`, one a second, then `45:a`; its PC Options at 56 s with `48:dpad_down:0.1` to `52:dpad_down:0.1` and `54:a`; the controls screen at 51 s with `49:a` (the first row) instead. In the pause menu: the career path up to `55:start`, then `56:dpad_down:0.1 57:dpad_down:0.1 58:a`, and `60:dpad_up:0.1 61:dpad_up:0.1 62:a`; the first row, Video Settings, with `64:a`
- A race against five cars, its introduction at 62 s and the start at about 71 s: `38:dpad_down 39:dpad_down 41:a 45.5:dpad_down:0.1 46.5:dpad_right:0.1 48:a 52:a 56:a 60:a 64:a 68:a 69.5:right_trigger:3`. `black` changes the camera, the third one in front of the car
- Rain in arcade: the arcade path with `47.2:dpad_down:0.1 47.6:dpad_right:0.1 47.9:dpad_right:0.1 48.2:dpad_right:0.1` before `49:a`
- The Effects page in the pause menu, at 64 s: its PC Options, then `dpad_down:0.1` at 63.2, 63.5, 63.8 and 64.1 and `64.4:a`
- PC Options over the city (Close Game is the last row, below it): `$career city+5:start city+6:dpad_down:0.1 city+7:dpad_down:0.1 city+8:a city+10:dpad_up:0.1 city+10.5:dpad_up:0.1 city+12:a`; its Race Display page with `dpad_down:0.1` at 14, 14.5, 15, 15.5 and 16 and `a` at 17, seen at 54 s; General with `dpad_up:0.1` and `a`. Order: Video, Graphics, Lighting, Light and Colour, Surfaces and Street, Ray Tracing (only where it can run), Effects, Weather and Nature, Lens and Camera, Race Display, Controls, General
- Audio options over the city, at about 45 s: `$career city+5:start city+6:dpad_down:0.1 city+7:dpad_down:0.1 city+8:a city+9.5:dpad_down:0.1 city+10:dpad_down:0.1 city+10.5:dpad_down:0.1 city+11:dpad_down:0.1 city+12:a`; `city+15:dpad_right:0.1` changes the music and `city+18:b city+19.5:b city+21:b` goes back to the wheel, where the song's notice shows at 53 s. Songs of the player go into `out/test/<name>/addons/music`; `XBE_VERBOSE=1` logs each as it plays. Earlier presses miss the menu
- Tokyo, in the city by 43 s: `$tokyo`. `$arcade` and `$rain` open the city the game offers first, San Diego: the loading screen names it
- A copy of a new name in `out/test` has no save, and every path but `$mainmenu` goes astray in it: reuse names, or look at the pictures
- Cheat codes, a text screen, by 38 s: `$mainmenu`, `dpad_up:0.1` at `menu+10.5` and 11.2, `a` at 12, `dpad_up:0.1` at 16.5 and 17.1, `a` at 18
- The map over a race, by 67 s: the career path up to `57:b`, then `59:right_trigger:4 62:back`. The blue notice hides at 60 s and is out at 63 s with `59:right_trigger:9` instead
- The main menu's walls are those of the profile's last city, so look at the building before naming it: a dome with a blue line beside Options is Tokyo, a black grid San Diego
- The menus with San Diego's walls, at about 73 s: the career path up to `55:start`, then `58:dpad_up:0.1 60:a 62:dpad_up:0.1 63:a 72:b`; its controls screen at 90 s with `76:dpad_up:0.1 77:dpad_up:0.1 80:a 84:a`
- The menus with Tokyo's walls, at about 90 s: the Tokyo Challenge path, then `70:start 73:dpad_up:0.1 75:a 77:dpad_up:0.1 78:a 87:b`; its controls screen at 101 s with `91:dpad_up:0.1 92:dpad_up:0.1 95:a 99:a`
- The title screen left alone goes back to the legal screen after 30 s, by 52 s: `menu+900:a` (without the movies)
- A new game, with the copy's `hdd` emptied (never the user's): the main menu at 41 s with `3:start 5:start 7:start 10:start 13:a 17:a 21:a 25:start 28:a 31:a 34:a 37:start`, the car shop at 56 s with `40:a 43:a 46:a 49:a`
- Race editor, at about 52 s: append `38:dpad_down:0.1` to `41:dpad_down:0.1`, then `43:a 45:dpad_up:0.1 47:a`; its help with `60:back`. The title screen shows at 29 s, the HUD's blue box at 64 s of the career path without `55:start`, and the map with `65:back`
- Garage: `MC3_GARAGE=1` with `$career` leads from the city straight to it, by 28 s. Customize Vehicle is `city+16:dpad_right:0.1 city+18:a`, the body shop `city+20:dpad_right:0.1 city+21:dpad_right:0.1 city+23:a`, its wheels `city+26:dpad_right:0.1 city+28:a`, where two to the left is camber (`dpad_left:0.1` at 32 and 34). The question to confirm starts on No: `dpad_up:0.1`, then `a`
- The costs of a frame's parts: `overlay = 3` in `settings.toml` shows the profiler and logs its figures every 10 s (`profiler:`), in ms for the game's thread, the renderer's and the GPU. The first runs compile shaders, which counts as drawing

- The menus by mouse: `menu+3:click_50_50` (the title), `menu+9:click_47_44` (the first profile), then the main menu from `menu+13`, Options at `click_42_59.7`; on San Diego's map (`city+5:back`, then from `city+6.5`) a race is at `click_62.9_73.9` and Yes at `click_60_77`; in the pause menu Options is at `click_68_42` and its PC Options at `click_69_60`. `point_x_y`, `back_x_y` and `wheel_n` are the others, in hundredths of the window

## 2. Run
- Build with plain `./dev.ps1` before copies of the game run: `-Target MC3` leaves `MC3.dll` older than the exe, and a copy then stops at a message about the compiler folder.
- One run: `tools/run.ps1`. Several at once: `tools/scenarios.ps1` (each in `out/test/<name>`, with a copy of the build and of the save; `-Settings @{ <name> = "language = 3" }` changes `settings.toml` in one of them, several lines as an array; 9 is Portuguese). Renderers: `tools/renderers.ps1`, whose bare settings may leave a path in another menu: look at its pictures, or give `scenarios.ps1` `renderer = "d3d11"` or `"vulkan"`.
- System Link: use `-Instances @{ b0 = 1; m2 = 2 }` with `$cruiseHost` and `$cruiseGuest` from `tools/paths.ps1`.
  Check the lobby and subsequent load visually. The network loading transition prints `script: the city` before the road is drawn.
  See [Multiplayer](../../../docs/MULTIPLAYER.md) for the whole command, settings, logs and current coverage.
- Wide pictures need a window of that shape, on any monitor: `-Settings @{ <name> = "width = 1720", "height = 720" }` for 21:9, 1920 by 540 for 32:9.
- In temporary traces use `LOGR`: `LOGI` and `LOGW` need `XBE_VERBOSE=1`.
- **Runs never show on the user's screen**: `tools/run.ps1`, and all that go through it, open the window on a desktop of its own (`tools/test_window.ps1`), without sound, and always windowed, so the monitor's resolution stays. Nothing else may start the game. DLSS's frame generation on Direct3D 12 makes nothing there, for want of the window's focus; on Vulkan it does. `-Visible` is for when the user asks to see it.
- A window on that desktop cannot be pictured, so the renderer writes the pictures itself (`XBE_SHOTS`, set by `run.ps1`); with frame generation, those made before the frame come beside it as `shot_17_1.png` and so on. The launcher, which draws without the renderer, has no pictures there.
- Look whether the user is playing another game before runs that use the graphics card: wait, and build at a low priority.
- After a change to Vulkan code, run it under Khronos' validation layer: conda-forge's `vulkan-validation-layers` for win-64, unpacked into `archives/tools/vulkan-layers`. Set `VK_ADD_LAYER_PATH` to the folder of `VkLayer_khronos_validation.json`, `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation`, `VK_KHRONOS_VALIDATION_LOG_FILENAME`, `VK_KHRONOS_VALIDATION_DEBUG_ACTION=VK_DBG_LAYER_ACTION_LOG_MSG`, and `VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true` for barriers. Two warnings about `vkGetDeviceProcAddr` are normal.
- The first build as a player has it: a copy without `ReClub3.dll` and with `out/build/release/compiler` in it, `MC3_LAUNCHER="3:1030,674"`, done by 110 s. Delete the copy's `ReClub3_built.txt` afterwards.
- A hidden run makes no sound; with `-Visible` it plays at 5% (`MC3_VOLUME`), which the user hears: keep it low, peaks scale with it.
- Look at the pictures, not only at the exit code. `tools/sheet.py` gives the overview; open the full-size picture to judge details.
- A run that reached the wrong screen proves nothing about the target: check that the pictures show it.
- Keep runs near one minute and run independent ones in parallel; go longer only for stability.

## 3. Measure
- `XBE_PERF=5` logs `work` (our time) and `frame` (including the wait). Target: the rate of `fps_cap` (60 by default), work well below its frame. In menus and races it has been 2–5 ms (median).
- During movies `work` is about 26–33 ms because the game itself waits for the movie; that is not our cost.
- Game speed: `MC3_CLOCK=1` logs the game clock against the real one every 5 s (loads and pauses lower it). Or compare the race clock in two pictures with the seconds between them; it must be 1:1.

## 4. Limits
- Never send real keys or force the window to the front: the user may be working on the machine. Ask them to try physical input.
- Mouse messages posted to a test window arrive without a position while the real pointer is elsewhere: feed `ImGuiIO::AddMousePosEvent` from temporary code instead.
- Close only the `MC3.exe` you started: match the process path under `out/test/` or the process id. Never close one the user opened.
- Sound quality and "feel" are judged by the user. The Windows peak meter only proves that sound comes out.
- State in the report what was not reached. `docs/STATUS.md` separates verified from unverified; keep it that way.
