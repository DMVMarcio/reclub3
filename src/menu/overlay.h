#pragma once
#include <cstdint>

// How the game is running, over its picture and in the launcher's look. F9 goes from nothing to the frame rate, to the
// details, and back. Also a word at the top of the picture for a moment.
namespace overlay {

enum Level : uint32_t { kOff, kFps, kDetailed, kProfiler, kLevels };
inline uint32_t g_level = kOff;  // the setting

void LoadFonts();                                       // into ImGui's, before its texture is made
bool Message(uint32_t msg, uintptr_t wp, intptr_t lp);  // of the game's window; true takes it
void Tell(const char* text);                            // an id of menu_text.cpp
void Draw();                                            // each frame, on ImGui

}  // namespace overlay
