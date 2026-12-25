#pragma once
#include <cstdint>

#include "core/input.h"

// What the first controller has on its buttons, for the prompts and the drawings of it.
namespace pad_signs {

enum Setting : uint32_t { kAutomatic, kXbox, kPlayStation, kSettings };
inline uint32_t g_setting = kAutomatic;
inline bool g_sharp = true;  // the game's own pictures of them drawn anew, finer

inline input::Kind Shown() {
    input::Kind kind = input::KindOf(0);
    if (g_setting == kXbox) return input::Kind::Xbox;
    // one that does not tell is most often in the shape of the older ones
    if (g_setting == kPlayStation && kind == input::Kind::Xbox) return input::Kind::PlayStation3;
    return kind;
}
inline bool PlayStation() { return Shown() != input::Kind::Xbox; }

// as they are written on the controllers, in every language
inline const char* StartWord() { return Shown() == input::Kind::PlayStation3 ? "START" : "OPTIONS"; }
inline const char* BackWord() {
    input::Kind kind = Shown();
    return kind == input::Kind::PlayStation3 ? "SELECT" : kind == input::Kind::PlayStation4 ? "SHARE" : "CREATE";
}

}  // namespace pad_signs
