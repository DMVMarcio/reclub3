// Typing on the game's on-screen keyboard: names of profiles and races, plates, codes. It asks each frame what was typed
// on a real keyboard, and presses its own keys with it, with their sounds and limits; the function it asks is empty.
#include <algorithm>
#include <cctype>

#include "input/typing.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kAsked = 0x3505BD;  // the on-screen keyboard's call returns there, with itself in esi

// of it: its keys, 100 pointers; whether it has capitals, and leaves its signs out
constexpr uint32_t kKeys = 0xAC, kKeyCount = 100, kHasCapitals = 0x52, kNoSigns = 0x54;
// of a key: its kind, and what it writes, also with capitals on
constexpr uint32_t kKind = 2, kWrites = 8, kWritesCapital = 0xC;
constexpr uint16_t kSign = 5;

bool Writes(uint32_t text, char letter) { return text && G<char>(text) == letter && G<char>(text + 1) == 0; }

bool Has(uint32_t keyboard, char letter) {
    for (uint32_t i = 0; i < kKeyCount; i++) {
        uint32_t key = R32(keyboard + kKeys + i * 4);
        if (!key || (G<uint8_t>(keyboard + kNoSigns) && G<uint16_t>(key + kKind) == kSign)) continue;
        if (Writes(R32(key + kWrites), letter)) return true;
        if (G<uint8_t>(keyboard + kHasCapitals) && Writes(R32(key + kWritesCapital), letter)) return true;
    }
    return false;
}

// the nearest the screen has to what was typed, 0 for nothing
char Nearest(uint32_t keyboard, char16_t typed) {
    if (typed == '\r') return '\n';  // its code for being done
    if (typed == '\b' || typed == ' ') return char(typed);
    for (char16_t letter : {typed, typing::WithoutAccent(typed)}) {
        if (letter <= ' ' || letter > '~') continue;
        for (int c : {int(letter), std::toupper(letter), std::tolower(letter)})
            if (Has(keyboard, char(c))) return char(c);
    }
    return 0;
}

}  // namespace

// The letters typed since the last call, cdecl(buffer, size), returns how many. Every empty function of the game that
// returns 0 is this one
X86_FUNC(sub_00131100) {
    uint32_t count = 0;
    if (R32(ctx.esp) == kAsked) {
        uint32_t keyboard = ctx.esi, buffer = R32(ctx.esp + 4), size = R32(ctx.esp + 8);
        for (char16_t typed : typing::Take())
            if (char letter = Nearest(keyboard, typed); letter && count < size) G<char>(buffer + count++) = letter;
    }
    ctx.eax = count;
    ctx.esp += 4;
}
