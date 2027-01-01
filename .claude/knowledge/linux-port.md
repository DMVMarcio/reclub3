# Subsystem Deep Dive: The Linux Version

## 1. Scope
The same port, native: no Wine. Vulkan alone draws; the game's code is recompiled on the player's computer as on Windows.
| Part | Where |
| :--- | :--- |
| Windows's names over SDL 3 and POSIX, for files that use them | `sdk/runtime/linux/` (`include/` has the headers, forced in front of every file: `crt.h`) |
| What has no counterpart worth imitating | `windows/` and `linux/` folders beside each other in `src/common`, `src/launcher`, `src/menu`; one header over both |
| Build | preset `linux`, `sdk/cmake/XbeLinux.cmake`, `linux_imports.awk`, `linux_exports.sh`, `linux_exports.version` |
| Build, test run, package, its compiler, menu entry | `tools/linux/{build,run,package,toolchain,add-to-menu}.sh` |

Left out: Direct3D 11 and 12, and the choice of a renderer with them (`src/menu/option_list.cpp`). FSR 3, DLSS and the frame generation of both are the same code as Vulkan's on Windows.

## 2. How the Two Halves Meet
- `ReClub3.so` takes the place of the delay-loaded DLL and is opened by `dispatch::Load`. `--dynamic-list=compiler/ReClub3.exports` binds its calls to
  itself directly; only what the executable exports (overrides, runtime, hooks, C++ exceptions) is looked for there.
- The executable reaches the recompiled bodies by weak jumps in `generated/game/imports.S`, which `linux/code_imports.cpp` fills in. Only those used are kept
  (`--gc-sections`).
- The list of overrides is made from the objects before the link. A pattern such as `sub_*` would export the jumps too, and a `.hidden` on a jump would
  pass on to the override of the same name: the game then runs without any override, which shows as `HalReturnToFirmware` at the start.
- Everything exported has the version `XBE_HOST`. The executable carries libc++abi and libunwind; without the version, the libstdc++ that video drivers and
  Vulkan layers bring along binds to them and crashes in `__dynamic_cast`.

## 3. Constraints
- Needs of the player's system: glibc 2.35, Vulkan 1.3, libstdc++ (DXC, and drivers anyway), X11 or Wayland. Loaded when there: libcurl (updates), PulseAudio, PipeWire or
  ALSA, a dialog for files (portal or zenity). `package.sh` refuses programs that ask for more than the C library.
- LLVM's own build of `lld` needs `libxml2.so.2`, gone from newer distributions: the package takes `clang-20` and `lld` of `toolchain.sh`.
- `wchar_t` has 32 bits, `LONG` is `long` (64 bits), `BOOL` is `bool`, `fs::path::c_str()` is `char*`.
- The thread that first calls `Video()` owns the windows and SDL's events; controllers are read as states by `core/input.cpp`.
- A release's Linux file is a **`.tar.gz` with "linux" in its name**. Version 1.0.3 on Windows takes any `.zip` with "reclub3" in its name as its update, so a
  `.zip` for Linux would break it.
- An update is put over the files in use by renaming, then `execv` starts it in the same process, which Steam goes on following.
- SIGTERM and the session's end close the port as its window's X does.

- NVIDIA's part for programs to call DLSS (`libnvsdk_ngx.a`) needs GNU's C++ library, which the executable does without: it stands alone in
  `lib/libReClub3-ngx.so` (`cmake/Upscalers.cmake`), and `src/upscale/linux/ngx_library.cpp` passes each call on. DLSS is offered when NVIDIA's driver has
  `libnvidia-ngx.so.1`; the launcher downloads the two libraries behind it (`src/launcher/linux/dlss_files.cpp`).
- HDR is what the compositor says of the window by Wayland's colour management (KDE Plasma 6, GNOME 48). X11 knows none, and gamescope, in the Steam Deck's
  game mode, shows programs an X11 display: no HDR there.

## 4. Building and Testing
- Ubuntu 22.04: `build-essential ninja-build rsync gawk`, CMake 3.25 or later, clang, lld and libc++ 20.1.8, and the headers of X11 (`libx11 libxext libxrandr
  libxcursor libxi libxfixes libxss libxtst`), `libwayland libxkbcommon libegl libdbus-1 libpulse libasound2 libpipewire-0.3`. Run: `xvfb imagemagick
  mesa-vulkan-drivers`, and `xdotool openbox` for keys and windows.
- On this computer that is the WSL distribution `reclub3` (made for it; the user's own `Ubuntu` is not ours to touch), with files in `archives/tools/linux`.
- `wsl -d reclub3 -- bash tools/linux/build.sh ReClub3 ReClub3_code`, then `tools/linux/run.sh <name> 30,45` with `MC3_INPUT` from `tools/paths.ps1`.
- There the processor plays the graphics card (llvmpipe): with `LOW=1 SCREEN=640x360` some 15 to 25 fps, with every effect at 320x180 about 5. Good for pictures, not for speed.
- `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` checks the use of Vulkan; its complaints are in `said.txt` of the run.
- `/mnt/c` takes no notice of capital letters, Linux's own disks do: check changes to file names with the game on `/root`.
- `shaders.bin` of Windows (`tools/shader_pack.ps1`) serves here: a shader's key is its source and the compiler, the same on both. `build.sh` brings it along.
- `LOGI` lines only show with `XBE_VERBOSE=1`, as in every release build.
- Test the network as an ordinary user (`setpriv --reuid`), since root may open ports 1000 and 1001, and as two machines: two `ip netns` with `veth` pairs on
  one bridge make a LAN with broadcasts in the distribution.
