#pragma once
#include <cstdint>

// The language the console is set to, which the game follows for its texts, menus and voices (src/game/language.cpp).
// It reads its texts as it starts, so a change waits for the next start.
namespace language {

enum Console : uint32_t { English = 1, Japanese, German, French, Spanish, Italian };  // XC_LANGUAGE

inline uint32_t g_console = English;  // the setting

// the one this run started with, taken at the game's first question, after the settings load
inline uint32_t Get() {
    static const uint32_t started = g_console;
    return started;
}

}  // namespace language
