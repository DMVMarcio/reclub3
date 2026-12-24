# Reference Ports

Read-only examples under `archives/recomps/`, built on the same SDK. Their game addresses never apply to us; their techniques do. BLACK has an MIT `LICENSE`, so its code may be adapted with attribution. RDR has **no license file** in this copy: study it, do not copy code from it.

| Roadmap item | Where to look |
| :--- | :--- |
| Keyboard, mouse, key prompts | BLACK `src/common/mouse_keyboard.cpp`, `src/game/mouse.cpp`, `src/game/prompts.cpp`; RDR `src/game/prompts.cpp` |
| Settings inside the game's menus | BLACK `src/game/options_menu.cpp`, `src/common/menu.cpp`; RDR `src/game/options_menu.cpp`, `src/app/menu.cpp` |
| Above the console's frame rate | RDR `src/game/frame_rate.cpp`: real frame length instead of a fixed step, frame-counted logic run once per console frame, clock kept in double precision |
| Widescreen, ultrawide, field of view | RDR `src/game/hud_widescreen.cpp`, `src/game/fov.cpp`; BLACK `src/game/hud.cpp` |
| Motion vectors, FSR | BLACK `src/d3d/motion.cpp`, `src/d3d/fsr.cpp`, `src/game/motion_vectors.cpp` |
| Ambient occlusion, blur control | RDR `src/game/ambient_occlusion.cpp`, `src/game/blur.cpp`; BLACK `src/game/ambient_occlusion.cpp` |
| Quit from the menu, FPS counter | BLACK `src/game/exit_menu.cpp`, `src/game/fps_counter.cpp` |

Both ports take the variable-step route to high frame rates. Ours is planned as interpolation because the game's step is fixed at 1/30 s; a variable step is the alternative to evaluate if the physics tolerate it.
