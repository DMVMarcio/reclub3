#include "common/ps2/material.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <set>
#include <string_view>

namespace ps2 {
namespace {

// Both consoles' materials: class, kind in the low 7 bits of the second word. The PS2's: textures (pointer to
// pointers), how many in the low 4 bits, the effect's name. The Xbox's: the effect's number, its values.
constexpr uint32_t kKind = 0x04, kKindBits = 0x7F;
constexpr uint32_t kPs2Textures = 0x10, kPs2Count = 0x20, kPs2Name = 0x28;
constexpr uint32_t kXboxEffect = 0x08, kXboxValues = 0x10;
constexpr uint32_t kSize = 0x40;  // enough for every material of the Xbox

// Values of the effect: what each is, then up to 0x40 bytes.
constexpr uint32_t kValueSize = 0x44, kValueTexture = 4;

// A texture by its name: class, kind and users, the name, a place for the texture.
constexpr uint32_t kByNameClass = 0x005DBF6C, kByNameKind = 0x0001CD02, kByNameSize = 0x10;

constexpr uint32_t kHolders[] = {0x05, 0x22, 0x23};  // materials that hold others: decals, hoods, lamps' casings
constexpr uint32_t kMostHeld = 16, kMostDepth = 4, kMostTextures = 8;

// The number of each effect of the Xbox version that a vehicle uses.
struct Effect {
    std::string_view name;
    uint32_t number;
};
constexpr Effect kEffects[] = {
    {"aa_chrome", 40},
    {"aa_trim", 41},
    {"black_matte", 49},
    {"car_decal", 52},
    {"car_window", 53},
    {"carbon_fiber", 54},
    {"carpaint", 55},
    {"chrome", 56},
    {"colored_glass", 57},
    {"default_shiny", 60},
    {"drop_shadow", 63},
    {"emissive_brakelight", 64},
    {"emissive_coplight_pass1", 65},
    {"emissive_coplight_pass2", 66},
    {"emissive_headlight", 67},
    {"emissive_reverselight", 68},
    {"emissive_taillight", 69},
    {"emissive_thirdbrakelight", 70},
    {"exhaust_chrome", 71},
    {"licenseplate", 72},
    {"lit_textured", 73},
    {"lit_textured_bike_forks", 74},
    {"lit_textured_damage", 75},
    {"masked_chrome", 77},
    {"more_chrome_wheel_hi_lod", 79},
    {"player_brakelight", 81},
    {"player_reverselight", 82},
    {"player_taillight", 83},
    {"rubber", 97},
    {"sprocket", 99},
    {"wheel_inner", 108},
    {"car_decal_chrome", 109},
    {"carpaint_novinyl", 110},
    {"distort", 113},
    {"rider_chrome", 84},
    {"rider_stealth", 111},
};
constexpr uint32_t kStealth = 111, kStealthWord = 0x41;  // of its own kind on the Xbox alone

// What a kind keeps besides the effect: colors, and numbers of the game's variables that it follows ("tintR").
struct Copy {
    uint8_t to, from, size;
};
struct Kind {
    uint8_t kind;           // the PS2's
    uint16_t word;          // the Xbox's second word, 0 for the same as the PS2's
    std::string_view last;  // a texture that only the Xbox's effect has, after the others
    std::array<Copy, 5> copies;
};
constexpr std::string_view kAround = "__envmap__", kShine = "__specular__";
constexpr Kind kKinds[] = {
    {0x01, 0x003, {}, {}},
    {0x04, 0, {}, {{{0x14, 0x30, 4}}}},
    {0x06, 0x306, {}, {{{0x14, 0x30, 16}}}},
    {0x07, 0x307, kAround, {{{0x14, 0x30, 16}}}},
    {0x08, 0, {}, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    {0x09, 0, {}, {{{0x14, 0x3C, 2}, {0x18, 0x30, 12}}}},
    {0x0A, 0, kAround, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    {0x0B, 0, {}, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    {0x0C, 0, {}, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    {0x0D, 0, {}, {{{0x14, 0x30, 9}, {0x20, 0x3C, 8}}}},  // the last two: textures of whole and of broken glass
    {0x0E, 0, kAround, {{{0x14, 0x3C, 2}, {0x18, 0x50, 16}, {0x28, 0x40, 1}, {0x2C, 0x30, 12}}}},
    {0x0F, 0, {}, {{{0x14, 0x30, 5}}}},
    {0x10, 0, {}, {{{0x14, 0x55, 1}, {0x18, 0x50, 4}, {0x1C, 0x40, 4}, {0x20, 0x30, 16}, {0x30, 0x54, 1}}}},
    {0x11, 0, {}, {{{0x14, 0x40, 4}, {0x18, 0x30, 16}, {0x28, 0x50, 4}}}},
    {0x12, 0, kAround, {{{0x14, 0x41, 4}, {0x24, 0x30, 12}, {0x30, 0x3C, 4}, {0x34, 0x40, 1}}}},
    {0x19, 0, {}, {{{0x14, 0x41, 4}, {0x18, 0x30, 16}, {0x28, 0x70, 4}}}},
    {0x20, 0, kAround, {}},
    {0x21, 0, {}, {{{0x14, 0x30, 8}}}},
    {0x24, 0, kShine, {}},
    {0x25, 0, kAround, {{{0x14, 0x40, 1}, {0x18, 0x34, 12}}}},
    {0x26, 0, kAround, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    {0x28, 0, {}, {{{0x14, 0x30, 4}}}},
    {0x29, 0, {}, {{{0x14, 0x30, 4}}}},
    {0x2A, 0, {}, {}},
    {0x2C, 0, {}, {}},
    {0x36, 0, {}, {}},
    {0x3D, 0, {}, {{{0x14, 0x30, 4}}}},
    {0x3E, 0, kAround, {{{0x14, 0x30, 4}}}},
    {0x40, 0x003, kAround, {}},
    {0x42, 0x042, {}, {}},
};

uint32_t NumberOf(std::string_view name) {
    name = name.substr(0, name.rfind(".shadert"));
    for (const Effect& effect : kEffects)
        if (effect.name == name) return effect.number;
    throw Broken("a material that the Xbox version does not have");
}

uint32_t ByName(Image& image, std::string_view name) {
    const uint32_t at = image.Add(kByNameSize + uint32_t(name.size()) + 1);
    image.Set(at, kByNameClass);
    image.Set(at + 4, kByNameKind);
    image.SetPointer(at + 8, at + kByNameSize);
    std::memcpy(image.At(at + kByNameSize, uint32_t(name.size())), name.data(), name.size());
    return at;
}

void Convert(Image& image, uint32_t old, uint32_t depth) {
    const uint32_t word = image.Get(old + kKind), number = word & kKindBits;
    if (!number) return;  // only a texture, at the same place on both
    const uint32_t at = image.Add(kSize);
    auto copy = [&](Copy c) { std::memcpy(image.At(at + c.to, c.size), image.At(old + c.from, c.size), c.size); };
    image.Set(at + kKind, word);

    if (std::ranges::find(kHolders, number) != std::end(kHolders)) {
        const uint32_t list = image.Follow(old + 0x30), held = image.Get(old + 0x38);
        if (held > kMostHeld || depth >= kMostDepth) throw Broken("a material of no known kind");
        for (uint32_t i = 0; i < held; ++i) Convert(image, image.Follow(list + i * 4), depth + 1);
        image.Set(at + kXboxEffect, 0xFFFFFFFFu);
        copy({0x14, 0x30, 4});
        copy({0x18, 0x38, 4});
        copy({0x1C, 0x34, 4});
        copy({0x20, 0x3C, 5});
        image.Replace(old, at);
        return;
    }

    const auto kind = std::ranges::find(kKinds, number, &Kind::kind);
    if (kind == std::end(kKinds)) throw Broken("a material of no known kind");
    const uint32_t effect = NumberOf(image.Text(image.Follow(old + kPs2Name)));
    const uint32_t textures = image.Follow(old + kPs2Textures), count = image.Get(old + kPs2Count) & 15;
    if (count > kMostTextures) throw Broken("a material of no known kind");
    // the PS2's sprocket says it has one more than it lists
    const uint32_t listed = count + (count == 0 && !kind->last.empty()), all = listed + !kind->last.empty();
    const uint32_t values = image.Add(all * kValueSize);
    for (uint32_t i = 0; i < listed; ++i) image.SetPointer(values + i * kValueSize + 4, image.Follow(textures + i * 4));
    if (!kind->last.empty()) image.SetPointer(values + listed * kValueSize + 4, ByName(image, kind->last));
    for (uint32_t i = 0; i < all; ++i) image.Set(values + i * kValueSize, kValueTexture);

    if (kind->word) image.Set(at + kKind, uint32_t(kind->word));
    if (effect == kStealth) image.Set(at + kKind, kStealthWord);
    image.Set(at + kXboxEffect, effect);
    image.SetPointer(at + kXboxValues, values);
    for (const Copy& c : kind->copies)
        if (c.size) copy(c);
    image.Replace(old, at);
}

}  // namespace

void ConvertMaterials(Image& image, uint32_t group) {
    const uint32_t list = image.Follow(group + 4), count = image.Get<uint16_t>(group + 8);
    std::set<uint32_t> all;  // two places may share one
    for (uint32_t i = 0; i < count; ++i)
        if (image.Get(list + i * 4)) all.insert(image.Follow(list + i * 4));
    for (const uint32_t at : all) Convert(image, at, 0);
}

}  // namespace ps2
