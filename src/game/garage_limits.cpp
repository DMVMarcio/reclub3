// Sizes past what the garage sells for each car. The game's own tables reach much further than its lists: rims from
// 12 to 28 inches, eight tire profiles, nine widths, 15 cm lower and 12.5 higher, all drawn and driven as any other.
// The lists come with each car's movie; here they get the entries they lack. Off, they stay the game's.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include "common/garage_limits.h"
#include "core/log.h"
#include "game/garage_flash.h"
#include "game/garage_limits.h"
#include "xdk/hle.h"

using namespace kernel;
using namespace garage_flash;

namespace {

constexpr uint32_t kParts = 0x557F04;  // the names of all parts, a list {array, u16 count} for each kind
constexpr uint32_t kRims = 0xE8, kProfiles = 0xF0, kWidths = 0xF8, kHeights = 0x100;  // of it
constexpr uint32_t kAddHeight = 0x274A80;                                             // thiscall(name)
constexpr uint32_t kFrontHeight = 0x16;                                               // of a car's data, u8[2]: which

// of the garage: how deep in its menus, and the name chosen at each depth
constexpr uint32_t kDepth = 0x448, kChosen = 0x1C8, kChosenSize = 40;

// Lower than the game's lowest, -15 cm. A car's data holds the place in the list, so they only go after the others.
constexpr uint32_t kGameHeights = 15;
struct Height {
    const char* name;
    float metres;
};
constexpr Height kLower[] = {{"rh_900", -0.175f}, {"rh_1000", -0.2f}, {"rh_1100", -0.225f}, {"rh_1200", -0.25f}};

// where a name goes: by its number, rh+600 being -600 and Profile_7 the tallest, first as in the game
int Order(const std::string& name) {
    const size_t digits = name.find_first_of("0123456789");
    if (digits == std::string::npos) return 0;
    const int number = std::atoi(name.c_str() + digits);
    return name[digits - 1] == '+' || name[0] == 'P' ? -number : number;
}

void Complete(X86Context& ctx, uint32_t swf, const std::string& list, uint32_t kind) {
    ArrayBackup names, status, price;
    if (!BackupFlashArray(ctx, swf, (list + "Names").c_str(), names) || names.items.empty()) return;
    if (!BackupFlashArray(ctx, swf, (list + "Status").c_str(), status) || status.items.size() != names.items.size() ||
        !BackupFlashArray(ctx, swf, (list + "Price").c_str(), price) || price.items.size() != names.items.size())
        return;
    struct Entry {
        std::string text;
        uint32_t name, status, price;
    };
    std::vector<Entry> all;
    for (size_t i = 0; i < names.items.size(); i++)
        all.push_back(
            {ReadCString(names.items[i].value, 32), names.items[i].value, status.items[i].value, price.items[i].value});
    const Entry sold = all.back();
    const uint32_t from = R32(kParts) + kind, array = R32(from);
    for (uint32_t i = 0; i < G<uint16_t>(from + 4); i++) {
        const uint32_t name = R32(array + i * 4);
        const std::string text = ReadCString(name, 32);
        if (std::none_of(all.begin(), all.end(), [&](const Entry& e) { return e.text == text; }))
            all.push_back({text, name, sold.status, sold.price});
    }
    if (all.size() == names.items.size()) return;
    std::stable_sort(all.begin(), all.end(), [](auto& a, auto& b) { return Order(a.text) < Order(b.text); });
    std::vector<uint32_t> columns[3];
    for (const Entry& e : all) {
        columns[0].push_back(e.name);
        columns[1].push_back(e.status);
        columns[2].push_back(e.price);
    }
    WriteFlashArrayStrings(ctx, swf, (list + "Names").c_str(), columns[0]);
    WriteFlashArrayStrings(ctx, swf, (list + "Status").c_str(), columns[1]);
    WriteFlashArrayStrings(ctx, swf, (list + "Price").c_str(), columns[2]);
    LOGI("Garage: %s with %zu entries, %zu of the game's", list.c_str(), all.size(), names.items.size());
}

}  // namespace

namespace garage_limits {

void Extend(X86Context& ctx, uint32_t swf) {
    if (!g_beyond || !swf || !R32(kParts)) return;
    Complete(ctx, swf, "RimSize", kRims);
    Complete(ctx, swf, "TiresProfile", kProfiles);
    Complete(ctx, swf, "TiresWidth", kWidths);
    for (const char* list : {"RideHeight", "RideHeightFront", "RideHeightRear"}) Complete(ctx, swf, list, kHeights);
}

void NameHeight(X86Context& ctx, uint32_t garage) {
    const uint32_t depth = R32(garage + kDepth);
    if (depth < 1 || depth > 6) return;
    const std::string chosen = ReadCString(garage + kChosen + depth * kChosenSize, kChosenSize);
    for (const Height& height : kLower) {
        if (chosen != height.name) continue;
        const std::string text = std::to_string(std::atoi(height.name + 3) / 100) + "\"\"";
        SetPersistentFlashStr(ctx, garage, R32(garage + 0x18), kStaticNamesVar, kNamesBuf, 200, text.c_str());
        SetPersistentFlashStr(ctx, garage, R32(garage + 0x18), kStaticDescVar, kDescBuf, 250, text.c_str());
        return;
    }
}

}  // namespace garage_limits

// Fills the lists of parts: cdecl(). The lower heights stay in it with the option off, for cars that already have one
X86_EXTERN_FUNC(__imp__sub_00270C10);
X86_FUNC(sub_00270C10) {
    __imp__sub_00270C10(ctx, base);
    const uint32_t parts = R32(kParts);
    if (!parts || G<uint16_t>(parts + kHeights + 4) != kGameHeights) return;
    const uint32_t esp = ctx.esp, ecx = ctx.ecx, text = (esp - 64) & ~15u;
    ctx.esp = text;
    for (const Height& height : kLower) {
        std::memcpy(HostPtr(text), height.name, std::strlen(height.name) + 1);
        ctx.ecx = parts;
        CallGuest(ctx, kAddHeight, {text});
    }
    ctx.esp = esp;
    ctx.ecx = ecx;
}

// How high a car's axle rides: thiscall(axle), a float in metres
X86_EXTERN_FUNC(__imp__sub_00270BE0);
X86_FUNC(sub_00270BE0) {
    const uint32_t height = G<uint8_t>(ctx.ecx + R32(ctx.esp + 4) + kFrontHeight);
    __imp__sub_00270BE0(ctx, base);
    if (height >= kGameHeights && height < kGameHeights + std::size(kLower))
        X87_ST(0) = kLower[height - kGameHeights].metres;
}

// Whether a size fits the car: thiscall(entry, axle). What does not is marked as not available
X86_EXTERN_FUNC(__imp__sub_00145DC0);
X86_FUNC(sub_00145DC0) {
    if (garage_limits::g_beyond) {
        Return(ctx, 1, 2);
        return;
    }
    __imp__sub_00145DC0(ctx, base);
}
