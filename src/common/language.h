#pragma once
#include <cstdint>

// The language of the game's texts, menus and voices. The game follows the console's (src/game/language.cpp) and has no
// Portuguese: that one runs over the game in English, whose texts the port replaces (src/game/translation.cpp). The
// game reads its texts as it starts, so a change waits for the next start.
namespace language {

enum Id : uint32_t { English = 1, Japanese, German, French, Spanish, Italian, Portuguese = 9 };  // XC_LANGUAGE

inline uint32_t g_setting = English;

// the one this run started with, taken at the first question, after the settings load
inline uint32_t Get() {
    static const uint32_t started = g_setting;
    return started;
}

inline bool Translated() { return Get() == Portuguese; }

// what the console tells the game
inline uint32_t Console() { return Translated() ? uint32_t(English) : Get(); }

}  // namespace language
