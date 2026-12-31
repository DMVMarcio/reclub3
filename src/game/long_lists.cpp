// The menus' lists past their 128th entry, which mods with many cars have. Flash keeps an entry by its number as text,
// and the game has those texts in a table that ends with "127": here it goes on.
#include <cstdio>

#include "kernel/memory.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kNames = 0x44C4C0, kNameSize = 4, kNameCount = 128;
constexpr uint32_t kMostNames = 1000;  // three digits and the end fill a place

uint32_t MakeNames() {
    const uint32_t names = mem::AllocSystem(kMostNames * kNameSize);
    for (uint32_t i = 0; names && i < kMostNames; i++) {
        char name[kNameSize + 1] = {};
        std::snprintf(name, sizeof(name), "%u", i);
        for (uint32_t c = 0; c < kNameSize; c++) G<char>(names + i * kNameSize + c) = name[c];
    }
    return names;
}

// The address of a name past the last one leads to the longer table; those of the game's own stay.
template <class R>
void Name(R& at) {
    const uint32_t offset = uint32_t(at) - kNames;
    if (offset < kNameCount * kNameSize || offset >= kMostNames * kNameSize) return;
    static const uint32_t names = MakeNames();
    if (names) at = R(names + offset);
}

}  // namespace

// Hooks where a name is about to be used: an entry is read or written, or a new list filled
void ListNameEcx(X86Context& ctx, uint8_t*) { Name(ctx.ecx); }
void ListNameEdi(X86Context& ctx, uint8_t*) { Name(ctx.edi); }
