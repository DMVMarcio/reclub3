# Subsystem Deep Dive: Runtime & Local SDK Patches

## 1. Scope
`sdk/runtime/` replaces the console: `kernel/`, `xdk/` (Direct3D 8, DirectSound, XNet, XAPI, Bink), `gpu/` (D3D12, D3D11, Vulkan), `audio/`, `core/` (input, log), `app/` (window, settings, panel, pacing). Library calls inside the game are redirected here through the `[symbols]` of `config/game.toml`.

## 2. How a Draw Travels
Game → `xdk/d3d8.cpp` (HLE functions, `g_state`) → `gpu/render_thread.cpp` (records the call, copies `State`) → backend (`d3d12.cpp`, `d3d11.cpp`, `vulkan.cpp`), with shared logic in `backend_common.cpp` and shader generation in `shaders.cpp`.

**Invariants**
- The render thread copies `gpu::State` in **ranges** (dirty `simple` registers, so a hook that changes one calls `gpu::MarkSimple` or the change only arrives at times; `vsc` up to `rt`; `material` to the end). A new field outside those ranges silently never reaches the backend. Put it after `material`, as `signed_part`.
- Anything that changes generated shader code must be part of the shader key (`PixelKey` in `gpu/shaders.h`).
- Behavior shared by the three backends goes in `backend_common.cpp` or `shaders.cpp`, not in one backend.
- The console's own objects live in guest memory, and inlined or library code reads them. When an API is replaced, the guest-visible fields must still be written.

## 3. Local Patches (compare with `archives/XboxXBERecomp`)
| Files | Change | Why |
| :--- | :--- | :--- |
| `xdk/d3d8.cpp` | Vertex and pixel shader objects are reference counted in guest memory; device fields `VertexShader` / `PixelShader` are written; pixel shader objects have the library's layout | State blocks take and release references by themselves; without it, vehicles' shaders were destroyed at boot |
| `xdk/d3d8.cpp`, `sdk/xdk/5849/signatures.toml` (`D3D_VertexShaderConstants`) | `KeepConstants`: `SetVertexShaderConstant1`, `SetVertexShaderConstant4` and constants declared with a shader are also written to the library's guest copy; the `Fast` setters skip it, as in the library | State blocks (D3DX effects) capture from that copy and wiped c9, the bone index scale: every skinned vertex used bone 0 |
| `gpu/backend_common.cpp` | `XBE_CAPTURE_INPUTS=1`: an F3 capture lists the vertex constants of every draw, not only small ones | Diagnosing skinning and lighting |
| `xdk/d3d8.cpp`, `gpu/state.h`, `gpu/shaders.{h,cpp}`, `gpu/backend_common.cpp` | `ADDSIGNED` / `REVSUBTRACTSIGNED` blends drawn as two passes (`BackendDraw`) | The source is a two's complement byte and the factors are ignored; hosts have no such blend |
| `xdk/d3d8.cpp`, `app/app.h`, `app/main.cpp` | `app::Pace(blanks)` honors the title's presentation interval | The game ran at twice its speed |
| `xdk/d3d8.cpp` (`UpVertices`) | The vertex ring is 4 MB, or 2 or 1 when less than 1 MB would stay free for the title | It shares the console's 64 MB; at 32:9 the title's surfaces are twice as wide and the ring failed to allocate |
| `app/main.cpp` | `XBE_PERF=<s>` logs work and frame times (median, 99%, max) | Measuring |
| `app/game_info.h`, `app/main.cpp` | `GameInfo::start`: a window of the game's own before the game is looked for, false leaves | The launcher |
| `app/main.cpp` (`ApplyNow`) | A window larger than the desktop's room is made smaller, in its shape | One of the screen's own size had its frame and part of the picture outside |
| `app/app.h`, `app/game_files.cpp` | `LookForGame`, `AssetsFolder`; `FindGame` split into `Search` | The launcher says whether the game is there without a message box |
| `core/input.{h,cpp}`, `app/game_info.h` | `Kind`, `KindOf`, `Device`, `Devices`, `Map`; `GameInfo::mapping`; SDL's DirectInput is on; every joystick is opened, one SDL has no mapping for asks the title for one and again at its first button press | Generic controllers, and prompts that name the buttons there are |
| `gpu/texturedumper.{h,cpp}` | `Maker`, `SetMaker`: pictures of the title's own in place of textures it knows by key or by their description, up to a size; `make` may answer `Loading` and is asked again; a texture with no picture keeps no key, so its draws look nothing up; a file of the player's pack comes before a made picture, also when it is added while the game runs | The buttons and letters drawn anew (`src/game/made_pictures.cpp`) |
| `gpu/texturedumper.{h,cpp}`, `gpu/pack_alpha.{h,cpp}`, `cmake/XbeRecomp.cmake` | `SetPacks`, `UsesOf`, `SetNames`: more folders of images in the title's order, one watch each, listed on a worker; names of other makers' packs that the title can tell, one picture for several textures, alpha of the PS2 (128 opaque) doubled as it loads (BC7 through `bcdec`, fetched at a fixed commit); several workers below normal priority; what a frame takes in is limited; an image no draw came back for is dropped after 15 s | Installed texture packs (`src/common/texture_packs.cpp`), packs made for PCSX2 (`src/common/pcsx2_names.cpp`) |
| `gpu/pack_memory.{h,cpp}`, `gpu/d3d12.cpp`, `gpu/d3d11.cpp`, `gpu/vulkan.cpp`, `cmake/XbeRecomp.cmake` | New: large images without compression become BC1 or BC3 (`stb_dxt`, fetched at a fixed commit); GPU copies stay within half of the card's memory, `XBE_TEXTURE_MB` for tests: idle ones are let go, new ones lose their largest levels | Packs were kept for the run, whatever they took |
| `kernel/files.cpp`, `kernel/kernel.h` | `SetOverlays`, `HasOverlay`: files of the disc `D:` that host files stand for, indexed by name once; the disc itself is never written | Mods (`src/common/mods.cpp`) |
| `kernel/objects.cpp`, `kernel/xboxkrnl.cpp`, `kernel/kernel.h` | `SetIrql`: from dispatch level on a thread holds one lock, and DPCs run at that level | XACT guards its queue of events (`0x408B9A`) from its timer's DPC (`0x4089CB`) by raising the level alone (`0x405A9E`); both ran at once and crashed when the processor was busy |
| `core/log.cpp` | `XBE_VERBOSE` | Full log in a release build |
| `kernel/xboxkrnl.cpp`, `kernel/kernel.h` | `FormatGuest` exported | Used by `src/game/debug.cpp` |
| `gpu/render_hooks.h`, `gpu/d3d12.cpp` | `RenderContext::Native`, `NativePicture`, `NativeDone`; pictures of R8G8B8A8_UNORM, R16G16B16A16_FLOAT and R32G32B32A32_FLOAT can be written in any order | Ray tracing, FSR 3, its frame generation and DLSS record into the renderer's own command list |
| `gpu/render_hooks.h`, `gpu/d3d12.cpp`, `gpu/d3d11.cpp`, `gpu/vulkan.cpp` | `PassInfo::vertices`; a pass takes up to 16 KB of constants (`kPassBytes`) and uploads only what it is given. With `PassInfo::vertex_reads` the vertex shader reads the pictures too, by `Load` | Rain and smoke draw thousands of drops and puffs that their vertex shader places; grass finds its ground and colour there |
| `gpu/render_hooks.h`, `gpu/d3d12.cpp`, `gpu/d3d11.cpp`, `gpu/vulkan.cpp` | `PassBlend::Max`: the larger colour of both stays | Shadows of the street (`src/game/sun_casters.cpp`): passes have no depth |
| `gpu/render_hooks.h`, `gpu/d3d12.cpp` | `RenderContext::NativeTexture`: from `Drawn`, the texture a stage read | Rays read the texture of what they hit |
| `gpu/render_hooks.h`, `gpu/vulkan.cpp`, `gpu/d3d12.cpp` | `RenderContext::NativeVulkan`, with `NativePicture` and `NativeTexture` as image views; `VK_KHR_ray_query` and the features it needs asked for where the card has them; `KeepTexture` holds a texture past its release (both renderers); `RenderHooks::Stopping` before the device goes | Ray tracing on Vulkan (`src/raytracing/vulkan_card.cpp`), whose views, unlike Direct3D 12's resources, count no references |
| `gpu/render_hooks.h`, `gpu/d3d12.cpp`, `gpu/d3d11.cpp`, `gpu/vulkan.cpp` | `RenderContext::PutDepth`: a depth read from one target over all of another | What the game draws after our scene passes (a tournament's smoke) stands behind the buildings |
| `gpu/d3d12.cpp` | A draw's vertex constants are uploaded only when they differ from the last draw's, and the hooks' copy is kept for that | About 1.3 ms of a busy street's frame |
| `kernel/threads.cpp` | `KTHREAD.ApcState.Process` (`+0x44`) points to one process for all | `XSetProcessQuantumLength` (`0x1354A`) writes through it, from the network thread `0x1B15D0` |
| `xdk/xnet.cpp` | `WSAStartup` returns the requested version | The game rejected the network stack |
| `xdk/xnet.cpp`, `app/app.h`, `app/settings.cpp`, `app/panel.cpp` | Optional `bind_ip` sets the socket's local IPv4 address and the advertised System Link address at startup | A VPN adapter can be used even when it does not carry Windows' default route |
| `xdk/xnet.cpp` | The local address is looked up every 3 s at most, and is the one of the way to the other player when that is known | Looking it up took part of every frame that asked, and with a VPN the wrong network's address was told |
| `gpu/render_hooks.h`, `gpu/backend_common.{h,cpp}`, `gpu/pass_hlsl.h`, the three backends | `g_hdr_taste` (peak, white, highlights) over what Windows tells of an HDR display, by `Hdr10Constants` | Many displays report no peak or a wrong one, and players want the white level of their own |
| `kernel/memory.{h,cpp}` | `kPhysicalSize` is 128 MB, as in a development kit; the ranges are compared without running over 32 bits | Mods, HD packs and the game's own reload of its texts ran out of 64. With 256 the game's textures break |
| `app/game_code.cpp`, `app/app.h` | `NeedsGameCodeBuild`, `StartGameCodeBuild`, `CancelGameCodeBuild`, `GameCodeBuildStatus`: the build on a thread of its own | The launcher shows its progress; without the launcher the SDK's own window stays |
| `app/main.cpp`, `core/log.{h,cpp}` | Faults of the host's code are logged with module and offset; the log's folder may have any letters (`InitW`) | Reports of players; user folders with accents |
| `app/main.cpp`, `app/game_code.cpp` | Functions for the monitor's scale are looked up at run time | Windows 10 before 1703 has none of them |
| `cpu/dispatch.cpp` | More functions of the C runtime are exported to the game's DLL | Builds for x86-64 without SSE4.1 call them for rounding |
| `gpu/d3d12.cpp`, `gpu/d3d11.cpp`, `gpu/vulkan.cpp` (`Sync`), `xdk/d3d8.cpp` | A target is written back to guest memory only as far as the texture there now goes | The address may have gone to a smaller texture, and the heap was overrun as a city loaded again |
| `core/cost.h`, `gpu/gpu_clock.h` (new), `gpu/render_hooks.h` (`RenderContext::Mark`), the three backends, `gpu/vulkan_api.h`, `gpu/render_thread.cpp`, `app/main.cpp` | Time of a frame's parts on the title's thread, the renderer's and the GPU (time stamps); the parts are numbers whose names the title knows. Nothing is measured until `cost::g_on`. Direct3D 12 needs a barrier before each stamp, or a pass gets the time of the one before | The profiler of F9 |
| `app/app.h` (`Settings::save_pack`), `app/main.cpp` | The folder that stands for the console's hard disk may be a pack's | The launcher's saves |
| `gpu/shader_store.{h,cpp}` (new), `gpu/shader_builds.{h,cpp}`, the three backends | Compiled shaders are kept between runs in `shadercache/<exe>_shaders.bin`; `shaders.bin` beside the executable gives the port's own passes to a first run (written with `XBE_KEEP_PASSES=1`; `Register(..., pass)` tells them from those made of the title's programs, which are never handed out) | Direct3D 12 and 11 compiled some hundreds of shaders in the first seconds of every start: hitches of up to 3 s |
| `gpu/texture_pool.{h,cpp}` (new), `gpu/d3d12.cpp` | Textures up to 8 MB are placed in heaps of 32 MB; each gives its place back as its last reference goes | A resource with memory of its own took up to a millisecond to make, and a screen makes a hundred at once |
| `gpu/backend_common.{h,cpp}` (`SettledSig`, `PackBudget`), the three backends | A texture whose memory stayed the same for 120 looks is looked at by samples, and as a whole once in 16; images of packs are given 3 ms of a frame | 3.5 MB hashed in each frame; all of a menu's images in one frame |
| `gpu/vertex.h` (`VertexBuffer::keep`, `whole`), the three backends (`KeptBuffer`) | Vertices of the hooks' own that stay the same are kept on the GPU, let go after 300 frames | The leaves of `src/game/foliage.cpp` were sent again with every draw, some 27 MB a frame |
| `gpu/render_thread.cpp` (`Header`, `kRecent`) | Recorded state is compared and copied in blocks of fixed sizes, against more of the recent ones | Time of the title's thread |
| `gpu/frame_pacer.{h,cpp}` (new), `gpu/d3d12.cpp` (`SwitchPairs`, `EnsurePairs`, `DrawGroup`), `gpu/render_hooks.h` (`RenderHooks::Between`, `MadePictures`, `g_frame_pairs`), `app/app.h` (`RefreshRate`) | While the title asks for pairs, the swap chain belongs to a queue of high priority and a thread that shows up to three pictures made between two frames and the frame itself, each at the part of a frame's time it is told. The frame may be left out (1.5X). The renderer draws all into pictures of their own | Frame generation (`src/game/frame_between.cpp`). On the renderer's own queue the second picture would wait behind the next frame whenever the GPU is the limit |
| `gpu/render_hooks.h` (`FramePresenter`, `g_frame_presenter`), `gpu/d3d12.cpp` (`CreateSwapChain`, `SwitchPairs`, `ResizeSwap`) | A library may show the frames itself: it gives the DXGI factory the swap chain is made with, and is told before and after each present, before the window changes and when the chain goes. Refused once, it is not asked again until another is wanted | DLSS's frame generation replaces the swap chain (`src/upscale/dlss_frames.cpp`) |
| `gpu/render_hooks.h`, `xdk/d3d8.cpp` | `TitleClear` is told the flags of the clear | The small map's clear of the alpha alone is made wider (`src/game/race_display.cpp`) |
| `linux/` (new), `cmake/XbeLinux.cmake`, `linux_imports.awk`, `linux_exports.sh`, `linux_exports.version` (new), `cmake/XbeRecomp.cmake` | The runtime on Linux: Windows's names over SDL 3 and POSIX, the game's code in a shared object ([linux-port.md](linux-port.md)) | The native Linux version. On Windows none of it is compiled |
| `cpu/x86_ops.h`, `cpu/dispatch.cpp`, `kernel/{boot,state}.cpp`, `core/input.cpp`, `app/{main,game_code,panel,settings}.cpp` | Short branches for what Linux has another way: exports, the code's library, its build on the player's computer, Vulkan as the only renderer | The same |
| `gpu/backend_common.{h,cpp}`, `gpu/vulkan.cpp`, `gpu/vulkan_api.{h,cpp}`, `gpu/{shader_builds,spirv,pack_memory,texturedumper}.cpp` | What belongs to DXGI, Direct3D and Windows's picture codecs is under `_WIN32`; the surface, the card's memory and picture files come from `linux/` there | The Vulkan renderer without the rest of Windows |
| `xdk/xnet.cpp` (`Higher`, `SendTo`, `SendBoth`, `HLE bind`) | Ports under 1024 that the system refuses are taken 30000 above; searches go to both, peers heard from there are answered there, and the title sees its own port. A socket on a chosen adapter listens on every address on Linux, and sends from that adapter | Linux keeps ports 1000 and 1001 for the administrator, and a socket bound to an address is deaf to broadcasts there: nobody found a game |
| `gpu/vulkan.cpp`, `gpu/vulkan_api.h` | The upload ring lies in the card's own memory where the processor sees all of it (`Memory::WideWindow`); kept vertices are copied there by the upload commands; state that a draw repeats is left out (`Recorded`); the hooks change a copy of the vertex registers, as reading the ring is slow | Vulkan was 10% behind Direct3D 12 and is now ahead: 148 to 175 fps at San Diego's start on an RTX 5070, its GPU time 3.9 to 2.9 ms |

Keep this table complete: every change under `sdk/` adds or updates a row here.

## 4. Extension Points (prefer these over new patches)
- `app::GameInfo` (`src/common/game_info.cpp`): settings load/save, window messages, ImGui, pad, rumble, `frame_aspect`.
- `gpu::RenderHooks` / `SetRenderHooks` (`gpu/render_hooks.h`): own passes, targets and shader changes on every renderer. One object, ours in `src/game/picture_hooks.cpp`; having it costs nothing measurable in a race.
- `gpu::texturedumper::SetPacks`: folders of images, the first that has a texture wins. `SetNames`: what a picture with a name of another kind stands for.
- `gpu::texturedumper::SetMaker`: swap a texture by the key of its pixels, on every renderer; `dump_textures = true` writes them out under that name.
- `dsound::SetMixHook` (`xdk/dsound.h`): sound mix.
- Built-in settings: `renderer` (`d3d12`, `d3d11`, `vulkan`), MSAA, anisotropy, HDR output, render scale, texture dump and replacement, `join_ip`, `bind_ip`; `--instance N` runs several copies for system link.

## 5. Known Limitations
- The shader compiler gives wrong results for calls nested in one another that take an array of matrix rows: write the row product as a macro, or one call at a time.
- Four of the game's sound effect blocks are not reproduced (`dsound: ... not reproduced` in the log, from `xdk/dsp_image.cpp`).
- A blend operation, format or state the runtime does not know may only show as a wrong picture: check the log with `XBE_VERBOSE=1` and an F3 capture.

## 6. Updating the SDK
1. Diff `sdk/` against `archives/XboxXBERecomp` (`diff -rq`) to list our patches.
2. Take the new upstream version in a separate commit, then reapply each row of Section 3, dropping what upstream fixed.
3. Update `sdk/UPSTREAM_COMMIT`, rebuild, and run the renderer comparison.
