#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>

// The language of the game's texts, menus and voices. The game follows the console's (src/game/language.cpp) and has no
// Portuguese: that one runs over the game in English, whose texts the port replaces (src/game/translation.cpp). The
// game reads its texts as it starts, so a change waits for the next start.
namespace language {

enum Id : uint32_t { English = 1, Japanese, German, French, Spanish, Italian, Portuguese = 9 };  // XC_LANGUAGE

inline uint32_t g_setting = English;
inline std::atomic<bool> g_started = false;

// the one this run started with, taken at the first question, after the settings load
inline uint32_t Get() {
    static const uint32_t started = [] {
        g_started = true;
        return g_setting;
    }();
    return started;
}

// the setting waits for the next start. Never while the game has not asked yet, as in the launcher
inline bool Changed() { return g_started && g_setting != Get(); }

// where a language stands in a row of the port's own texts: English, Spanish, French, German, Italian, Portuguese
constexpr size_t kColumns = 6;
constexpr size_t Column(uint32_t id) {
    constexpr uint32_t kOrder[kColumns] = {English, Spanish, French, German, Italian, Portuguese};
    for (size_t i = 0; i < kColumns; i++)
        if (kOrder[i] == id) return i;
    return 0;
}

inline bool Translated() { return Get() == Portuguese; }

// what the console tells the game
inline uint32_t Console() { return Translated() ? uint32_t(English) : Get(); }

}  // namespace language
