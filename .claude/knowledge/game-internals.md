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
| `0x20BB00` / `0x20BAB0` | Fixed step from cdecl(rate, substeps) / measured delta; both only called by `0x20880` |
| `0x9BE00` | thiscall(fps): frame times above which the city drops detail (`0xA0A60`, 17 and 20 ms at 60) |
| `0x4B13B0` | Frames per piece of tyre mark: 1 at 30 fps, 2 when `0x4B4E8C` is 1. Also tested at `0x12D946` and `0x355591`, for averages kept from frame to frame |
| `0x2D27C0` | Sets the presentation interval from an index 0–6, kept in `0x4B4E8C`; callers `0x29123`, `0x2918F`, `0x1B5894` |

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

## 4. Overrides and Hooks in Place
| Where | What |
| :--- | :--- |
| `src/game/files.cpp` | `sub_00017A60` returns the same position for every file |
| `src/game/debug.cpp` | `sub_00019070` logs the game's fatal errors; `sub_001E2D40` prints its debug messages with `MC3_DEBUG` |
| `config/game.toml` | `BinkWait` / `BinkNextFrame` named by hand; `[[hook]]` at `0x4085D7` → `ReadSampleTime` |

`0x1E2D40` is a bare `ret` shared by every empty function of the game, so its override must check that the argument is a format string.

## 5. Menus (for scripted input)
Main menu order: Career, Tokyo Challenge, Arcade, Networking, Race Editor, Go to Garage, Options, Quit Game. "Go to Garage" asks for confirmation with **No** preselected.

The camera flies between menu screens along `anim/t_<from>to<to>.anim` (`t_mtoc` = main to career), at elapsed / length: `0x50F160` / `0x50F168`, in seconds. The length was 3.0 in a capture; the class default is 1.0 (`0x158DD8`), and the tuning names are "Menu Transitions" and "City Transitions" (`0x1597A0`).

## 6. Not Yet Mapped
Camera and object matrices, the code that reads the `.ui` menu files, HUD drawing, vehicle data in memory, the game's file layer, network session code.
