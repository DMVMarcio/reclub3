<p align="center">
  <img src="docs/media/banner.png" alt="ReClub 3 — Midnight Club 3: DUB Edition Remix Native PC Port" width="100%">
</p>

<h1 align="center">ReClub 3</h1>

<p align="center">
  <strong>Rebuilt for PC. Tuned for the Streets. Driven Together.</strong><br>
  Unofficial native Windows and Linux PC port of <em>Midnight Club 3: DUB Edition Remix</em> (original Xbox), statically recompiled with <a href="https://github.com/TGP482/XboxXBE-Recomp">Xbox XBE Recomp</a>.
</p>

<p align="center">
  <a href="https://github.com/DMVMarcio/reclub3/releases"><img src="https://img.shields.io/github/v/release/DMVMarcio/reclub3?style=flat-square&color=e41e2d&label=Release" alt="Release"></a>
  <img src="https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011%20%7C%20Linux%20(x64)-1a1f2e?style=flat-square" alt="Windows 10/11 and Linux x64">
  <img src="https://img.shields.io/badge/Renderers-D3D11%20%7C%20D3D12%20%7C%20Vulkan-1a1f2e?style=flat-square" alt="Renderers">
  <img src="https://img.shields.io/badge/Ray%20Tracing-D3D12-e41e2d?style=flat-square" alt="Ray Tracing">
  <img src="https://img.shields.io/badge/Multiplayer-Co--op%20Career%20%26%20Party-1a1f2e?style=flat-square" alt="Multiplayer">
</p>

> **No game files are included.** ReClub 3 requires your own legal copy of *Midnight Club 3: DUB Edition Remix* for the original Xbox (`default.xbe` extracted files or `.iso` disc image).

---

## Quick Start (How to Play)

1. Download the latest **`ReClub3-vX.Y.Z-Windows-x64.zip`** from [Releases](https://github.com/DMVMarcio/reclub3/releases) and extract it to a writable folder (e.g. `C:\Games\ReClub3`).
2. Place your own copy of *Midnight Club 3: DUB Edition Remix* (Xbox) inside the **`assets/`** folder — either the `.iso` disc image or the extracted game files containing `default.xbe`.
3. Run **`ReClub3.exe`**. On the first launch, ReClub 3 automatically recompiles the game code (`ReClub3.dll`) locally using the bundled toolchain inside the launcher — no Visual Studio or external tools needed.
4. Pick a graphics profile (**Original** to **Ultra**), adjust your settings, and press **Play**.

> **RecompLauncher:** ReClub 3 ships a native `recomplauncher.json` at the root of every release zip. Add it directly through [RecompLauncher](https://recomplauncher.com) for automatic setup, settings sync, and save backups.

### System Requirements
- **OS:** Windows 10 (any build) or Windows 11 (64-bit). All required Visual C++ 2015–2022 runtime DLLs and `d3dcompiler_47.dll` are bundled.
- **Linux:** glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Fedora 36, Arch, SteamOS 3.5) and a Vulkan 1.3 driver. See [Linux](#linux).
- **CPU:** Any x86-64 processor (compiled with baseline `-march=x86-64` / SSE2 — no SSE4.1/4.2 or AVX required).
- **GPU:** Direct3D 11, Direct3D 12, or Vulkan compatible graphics card. **Ray Tracing** needs Direct3D 12 or Vulkan, as do **FSR 3**, **DLSS** (RTX) and frame generation.

### Linux

A native version, without Wine or Proton. It draws with Vulkan. It is **experimental**: it has not run on a real graphics card yet, so please [tell us](https://github.com/DMVMarcio/reclub3/issues) how it goes.

1. Download **`ReClub3-vX.Y.Z-Linux-x64.tar.gz`** and unpack it: `tar xzf ReClub3-vX.Y.Z-Linux-x64.tar.gz`.
2. Put your `.iso` or your extracted files in `ReClub3/assets/`.
3. Run **`./ReClub3`**. The first start compiles the game's code with the compiler in the package, in two or three minutes.

- `./add-to-menu.sh` adds it to the applications menu. In Steam, add `ReClub3` as a non-Steam game.
- Choosing files needs a desktop portal or `zenity`, and updates from the launcher need `libcurl` and `tar`. Most systems have them.
- FSR 3, DLSS and frame generation are offered as on Windows. DLSS needs NVIDIA's own driver, and HDR output a Wayland desktop with HDR on.
- Players on Linux and Windows can play together, with the same version of ReClub 3.

---

## What ReClub 3 Adds & Modifies

ReClub 3 expands the static recompilation with major gameplay, multiplayer, tuning, modding, compatibility, and visual upgrades — while keeping every enhancement toggleable so you can restore the exact original Xbox experience anytime (even mid-drive with **F8**).

### Co-op Career & Multiplayer Room
- **Room (`F10 > Multiplayer`):** Host or join a room of up to 4 players over LAN, direct IP, or virtual LAN (Radmin / Hamachi). Membership stays active across menus, loading screens, driving, and the garage.
- **Votes on the Road:** Propose Career races, Arcade events, or city changes and vote on the road (**`LB + A` / `F1`** to accept, **`LB + B` / `F2`** to decline) without pausing.
- **Shared Traffic:** One player's computer leads the traffic of the city and sends it to the others (UDP `31031`), with a limit to choose. Pedestrians are each player's own.
- **40 Hz Hermite/Slerp Smoothing:** Smooth remote vehicle interpolation during free roam and races.
- **Multiplayer Street Garages:** Drive up to native street garages (`six-one-nine customs`, etc.) to open doors, customize or swap vehicles from your career garage, and return directly outside with your party intact.
- **Per-Save Career Progression:** Each player keeps their own save cars, money, unlocks, and reward eligibility — higher-progress players can help friends in earlier races.
- **Native Connect by IP & VPN Auto-Detect:** Built-in **Connect by IP** entry in the Networking menu, automatic Radmin/Hamachi VPN adapter detection in `XNADDR`, start-line sync barrier while peers load, synchronized Return to Lobby, and defunct Xbox Live badges removed.
- Full setup guide: [docs/MULTIPLAYER.md](docs/MULTIPLAYER.md).

### Native Garage Wheel Stance (Camber & Spacing)
- Live **Camber & Spacing** tuning injected directly into the Garage **Wheels** carousel using **native Flash submenus** and full controller/mouse navigation.
- Adjust wheel camber and track spacing on local 4-wheel cars and preview changes directly inside the garage and out on the streets.

### ReClub 3 Launcher, Save Packs & Mod Manager
- **Integrated First-Run Build & Auto-Updater:** First-time code generation runs directly inside the modern ReClub 3 launcher with live progress, ETA, and stage indicators. Standalone installs also check GitHub Releases for new versions with a popup changelog and persistent update button (automatically disabled when launched via RecompLauncher).
- **Graphics Profiles & Custom Profiles:** Switch between **Original**, **Balanced**, **High**, **Ultra**, or create your own named/colored profiles. Supports mouse, keyboard, and controller (`Page Up`/`Page Down` or bumpers to switch tabs, `Start` to play).
- **Save Pack Manager:** Create, switch, import, and isolate multiple save packs under `save_packs/` without overwriting your main `hdd/` save.
- **Mod Manager & Automatic PS2 Mod Converter:** Enable, disable, and reorder mods with VFS archive overrides, and an automatic **converter for PS2 mods**: cars, parts, rims, decals, menus, textures, texts and engine sounds.
- **Mods With Scripts & 3D Models:** Creators can bring Blender models into the city and script them in Lua: creatures, ramps, tracks, game modes. Sandboxed, no `.dll` files. See the [modding guide](docs/MODDING.md).
- **Texture Packs (Native & PCSX2):** Drag-and-drop `.zip` or folder texture packs (over ~4,900 compatible PCSX2 textures supported out of the box), plus built-in texture dumping (`F10`) to PNG/DDS (BC7).
- **Custom Music Library:** Add MP3, OGG (Vorbis), WAV, or FLAC files and folders as standalone in-game radio categories or mixed with the original soundtrack.
- **F10 Sandbox & Debug Tools:** Every option of the launcher, the multiplayer room and tools for tests, over the running game, and the **F9** performance overlay.

### Engine, Performance & Compatibility
- **128 MB DevKit RAM Pool:** Expanded Xbox physical memory pool from 64 MB to **128 MB** to prevent out-of-memory crashes with heavy mods, HD packs, and multiplayer.
- **Three Rendering Backends:** Direct3D 11, Direct3D 12, and Vulkan (with automatic fallback).
- **Unlocked Frame Rate:** Native 60 FPS default in every profile, 30 FPS console cap, monitor refresh rate, 120 FPS, or unlimited — plus **Console Timing** toggle.
- **Native Ultrawide:** Full 21:9 up to 32:9 gameplay rendering and **Fill Window** mode (loading screens and movies stay 16:9).
- **Full Windows 10/11 & Legacy x64 Compatibility:** Dynamic DPI API loading, Win10/11 compatibility manifest, `-march=x86-64` (SSE2 baseline), bundled VC++ 2015–2022 runtime DLLs, wide-path Unicode logging (`logs/mc3.log`), and host + guest crash dumps (`CrashDumps/`).
- **6 Languages + PT-BR Translation:** English, Spanish, French, German, Italian, and a built-in **Brazilian Portuguese (`Português (BR)`)** translation.
- **Modern Input & Mouse-in-Menus:** SDL3 support for Xbox, PlayStation, Switch, and generic controllers (with interactive remapping & automatic button icon switching), full mouse support across menus/garage/world map, free camera around the car, and direct keyboard typing on text-entry screens.

### Next-Gen Visual Enhancements (All Optional)
- **Ray Tracing (D3D12):** Toggleable Ray Traced Shadows, Ambient Occlusion, Road Reflections, Car Reflections, and Bounced Light.
- **Upscaling:** **FSR 1** (any GPU/API), **FSR 3** (any GPU, D3D12 or Vulkan), and **DLSS** (NVIDIA RTX, D3D12 or Vulkan, downloaded on demand in the launcher).
- **Frame Generation:** **FSR 3** on any card with DirectX 12 or Vulkan (RTX 20/30, AMD and Intel included), from 1.5X to 4X, and **DLSS** on the RTX 40 and 50 series (up to 6X on the 50), off by default, with an Automatic mode for monitors faster than the computer.
- **Lighting & Atmosphere:** Dynamic headlights/street lamps/tail lamps/neon, headlight & lamp shadows, volumetric light beams & beam shadows, distance fog, HDR lighting, natural glow, sun & moon with dynamic shadows and god rays, bounced neon/window light, volumetric clouds, ground mist, stars & far city lights.
- **Weather & Surfaces:** Lit rain drops, puddle splashes (blocked under roofs/bridges), wet car droplets, lightning, puddles, PBR car paint clearcoat, surface relief & detail grain, parallax window depth, sharp scratches & broken glass, street steam, leaves & litter, swaying trees, volumetric foliage, interactive grass tufts, and pedestrian physics/density.
- **HD UI & Race Display:** Redrawn high-resolution text, button icons, menu images, brand logos, speed gauges (`mph` / `km/h`), and corrected **Map Alignment**.
- **Camera & Motion:** Per-object motion blur (with motorcycle rider/fender fixes), replay depth-of-field (off by default), and camera lens raindrops.

---

## Shortcuts & Controls

| Shortcut | Function |
| --- | --- |
| **F10** / **LB + RB** in a menu | Open ReClub 3 in-game panel (options, multiplayer, tools) |
| **F11** / **Alt + Enter** | Toggle fullscreen / windowed |
| **F9** | Cycle performance overlay (FPS → detailed → profiler, with the measured cost of each part → off) |
| **F8** | Instant console-original comparison toggle |
| **F7** | Toggle **Photo Free Cam** (WASD move, E/Space up, Q/Ctrl down, Mouse/Arrows/R-Stick look, Shift fast, Alt slow) |
| **H** | Hide / show 100% of in-game HUD while in Photo Free Cam |
| **F1** / **LB + A** | Accept what a player proposes |
| **F2** / **LB + B** | Decline it |
| **Shift** (at launch) | Force open the launcher when disabled |

### Default Keyboard Mapping

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| `W` / `S` | Accelerate / Brake | `Arrows` | D-pad |
| `A` / `D` | Steer (gradual or instant) | `Enter` / `Esc` | Start |
| `Space` | A (Accept) | `Tab` | Back |
| `Ctrl` | B (Weight Transfer) | `C` / `E` | Black (Camera) / White (Headlights, Enter Event) |
| `Shift` / `Q` | X (Nitro) / Y (Look Back) | `F` / `R` | L3 / R3 |
| `I` `J` `K` `L` | Right Stick (Free Camera) | `Num 8` / `Num 2` | Left Stick Up / Down |

Mouse also works directly inside menus, the garage, and the city map (scroll wheel navigates/zooms, right-click goes back).

---

## Command-Line Options & Environment Variables

- `--play`: Skip the ReClub 3 launcher and start straight into the game (builds `ReClub3.dll` automatically on first run if needed).
- `--party-host` / `--party-join=<IP>`: Host or join a room at launch.
- `--instance N`: Run a second isolated instance (`hddN`, `logs/mc3-N.log`) for local multiplayer testing.
- `MC3_VOLUME=<0-100>`: Override master volume percentage.
- `XBE_VERBOSE=1`: Enable verbose debug logging in `logs/mc3.log`.
- `XBE_PERF=<seconds>`: Periodically log frame-time percentiles.
- `MC3_LAUNCHER=0`: Skip the launcher for one run.

---

## Building from Source

Requires **Visual Studio 2022 Build Tools** (Desktop development with C++ & CMake), **Clang 20** (in `archives/tools/llvm`), and your own `assets/default.xbe` (not included in Git).

```powershell
# Configure and build Release (x86-64 baseline SSE2)
./dev.ps1

# Package a clean, asset-free release zip with recomplauncher.json
.\release.bat ReClub3-v1.0.0-Windows-x64
```

The Linux version is built with `tools/linux/build.sh` (also from WSL) and packed with `tools/linux/package.sh`. What they need is in [linux-port.md](.claude/knowledge/linux-port.md).

*Note: `add_xbe_image()` requires `assets/default.xbe` at compile time to extract symbols, SHA-1, and link tables (`imports.def` / `code.lib`). Because copyrighted game files are never committed or uploaded, official releases are packaged locally via `release.bat` (without `assets/` or `ReClub3.dll`) and published to GitHub Releases.*

---

## Documentation

- [docs/MULTIPLAYER.md](docs/MULTIPLAYER.md) — System Link, the room, VPN (`bind_ip` / `join_ip`), and Co-op Career guide
- [docs/STATUS.md](docs/STATUS.md) — Detailed technical status and SDK patches
- [docs/ROADMAP.md](docs/ROADMAP.md) — Planned improvements
- [THIRD_PARTY.md](THIRD_PARTY.md) — Third-party libraries, fonts, and optional upscalers (FSR 3 / DLSS)

---

## Legal & Credits

- *Midnight Club 3: DUB Edition Remix* is a trademark of Rockstar Games / Take-Two Interactive. This is an **unofficial, non-commercial fan project** and is not affiliated with or endorsed by Rockstar Games.
- **No copyrighted game assets, disc images, or compiled game code (`ReClub3.dll`) are distributed** in this repository or its releases.
- Built on [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp), SDL3, Dear ImGui, Zydis, toml++, miniz, DirectXShaderCompiler, AMD FidelityFX FSR 3, and optional NVIDIA DLSS.
- Typography: **Barlow** & **Barlow Condensed** (`OFL-Barlow.txt`).
