#pragma once
#include <cstdint>
#include <string>

// What the player types while a screen of the game asks for a text. Its on-screen keyboard was made to take a real one
// too, which the console's game had disconnected (src/game/text_entry.cpp).
namespace typing {

inline bool g_enabled = true;  // the setting

// The game's thread, each frame such a screen is in view: the letters since the last call, in the order typed.
// '\b' and '\r' are the keys of those names
std::u16string Take();
bool Active();  // such a screen is in view. Any thread
bool Used();    // something was typed since the last call

// the window's messages, on its thread
void Message(uint32_t msg, uintptr_t wp, intptr_t lp);
void Type(const std::u16string& text);  // as if typed, for test runs

char16_t WithoutAccent(char16_t letter);

}  // namespace typing
