#pragma once
#include <cstdint>

// The language the console is set to, which the game follows for its texts, menus and voices (src/game/language.cpp).
// Read once, as it starts.
namespace language {

enum Console : uint32_t { English = 1, Japanese, German, French, Spanish, Italian };  // XC_LANGUAGE

inline uint32_t g_console = English;

inline uint32_t Get() { return g_console; }

}  // namespace language
