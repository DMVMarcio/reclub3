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
constexpr uint32_t kSize = 0x50;  // enough for every material of the Xbox

// Values of the effect: what each is, then up to 0x40 bytes.
constexpr uint32_t kValueSize = 0x44, kValueTexture = 4;

// A texture by its name: class, kind and users, the name, a place for the texture.
constexpr uint32_t kByNameClass = 0x005DBF6C, kByNameKind = 0x0001CD02, kByNameSize = 0x10;

constexpr uint32_t kHolders[] = {0x05, 0x22, 0x23};  // materials that hold others: decals, hoods, lamps' casings
constexpr uint32_t kMostHeld = 16, kMostDepth = 4, kMostTextures = 8;

// The number of each effect of the Xbox version that vehicles and their parts use.
struct Effect {
    std::string_view name;
    uint32_t number;
    uint16_t word = 0;    // the second word of its materials, where the kind does not tell it
    uint8_t as_kind = 0;  // the kind that it has on the Xbox, where the PS2's is a plain one
};
constexpr Effect kEffects[] = {
    {"aa_chrome", 40},
    {"aa_trim", 41},
    {"bike_brake_rotor", 47},
    {"bike_brake_rotor_no_glow", 48},
    {"black_matte", 49},
    {"brake_caliper", 50},
    {"brake_rotor", 51},
    {"car_decal", 52},
    {"car_window", 53},
    {"carbon_fiber", 54},
    {"carpaint", 55},
    {"chrome", 56},
    {"colored_glass", 57},
    {"davin_speed_reflector_insert", 58},
    {"default_shiny", 60},
    {"default_shiny_rim", 61},
    {"default_shiny_rim_no_alpha", 62, 0x003},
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
    {"more_chrome_wheel", 78},
    {"more_chrome_wheel_hi_lod", 79},
    {"more_chrome_wheel_hi_lod_aa", 80},
    {"player_brakelight", 81},
    {"player_reverselight", 82},
    {"player_taillight", 83},
    {"rider_chrome", 84},
    {"rider_cloth", 85},
    {"rider_cloth_detailmap", 86},
    {"rider_hair", 87},
    {"rider_helmet_matte", 88, 0x037, 0x37},
    {"rider_helmet_shiny", 89},
    {"rider_leathers", 90},
    {"rider_reflective", 91},
    {"rider_skin", 92},
    {"rider_stealth", 111, 0x041},
    {"rider_vinyl_jacket", 93},
    {"rider_visor_astronaut", 94, 0, 0x36},  // one texture only, unlike the others of its kind
    {"rider_visor_mirrored", 95, 0, 0x36},
    {"rider_visor_normal", 96},
    {"rubber", 97},
    {"single_pass_wheel", 98},
    {"sprocket", 99},
    {"tex_overlay_chrome_wheel_hi_lod", 100},
    {"tire", 101},
    {"wheel_floating_poly", 107},
    {"wheel_inner", 108},
    {"car_decal_chrome", 109},
    {"carpaint_novinyl", 110},
    {"distort", 113},
};

// The texture that only the Xbox's effect has, for the PS2 draws the surface twice.
enum class Extra : uint8_t {
    kNone,
    kAround,       // the picture of what is around, by name
    kShine,        // that of a light's shine
    kSecond,       // the one of the PS2's second drawing
    kSecondFirst,  // the same, before the others
};
constexpr std::string_view kAround = "__envmap__", kShine = "__specular__";
constexpr uint32_t kPs2Second = 0x24, kSecondTextures = 0x08;  // that drawing, and its textures as in the first

// What a kind keeps besides the effect: colors, textures of its own, and numbers of the game's variables that it
// follows ("tintR").
struct Copy {
    uint8_t to, from, size;
};
struct Kind {
    uint8_t kind;   // the PS2's
    uint16_t word;  // the Xbox's second word, 0 for the same as the PS2's
    Extra extra;
    std::array<Copy, 8> copies;
};
constexpr Copy kWheelWear = {0x18, 0x4C, 1}, kWheelTextures = {0x1C, 0x38, 12};  // still, turning, turning fast
constexpr Copy kWheelSpeeds[] = {{0x28, 0x48, 4}, {0x2C, 0x44, 4}};              // when one becomes the next
constexpr Kind kKinds[] = {
    {0x01, 0x003, Extra::kNone, {}},
    {0x04, 0, Extra::kNone, {{{0x14, 0x30, 4}}}},
    {0x06, 0x306, Extra::kNone, {{{0x14, 0x30, 16}}}},
    {0x07, 0x307, Extra::kAround, {{{0x14, 0x30, 16}}}},
    {0x08, 0, Extra::kNone, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    {0x09, 0, Extra::kNone, {{{0x14, 0x3C, 2}, {0x18, 0x30, 12}}}},
    {0x0A, 0, Extra::kAround, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    {0x0B, 0, Extra::kNone, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    {0x0C, 0, Extra::kNone, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    // the last two: textures of whole and of broken glass
    {0x0D, 0, Extra::kNone, {{{0x14, 0x30, 9}, {0x20, 0x3C, 8}}}},
    {0x0E, 0, Extra::kAround, {{{0x14, 0x3C, 2}, {0x18, 0x50, 16}, {0x28, 0x40, 1}, {0x2C, 0x30, 12}}}},
    {0x0F, 0, Extra::kNone, {{{0x14, 0x30, 5}}}},
    {0x10, 0, Extra::kNone, {{{0x14, 0x55, 1}, {0x18, 0x50, 4}, {0x1C, 0x40, 4}, {0x20, 0x30, 16}, {0x30, 0x54, 1}}}},
    {0x11, 0, Extra::kNone, {{{0x14, 0x40, 4}, {0x18, 0x30, 16}, {0x28, 0x50, 4}}}},
    {0x12, 0, Extra::kAround, {{{0x14, 0x41, 4}, {0x24, 0x30, 12}, {0x30, 0x3C, 4}, {0x34, 0x40, 1}}}},
    {0x13, 0, Extra::kSecond, {{{0x14, 0x30, 4}}}},
    {0x14, 0, Extra::kSecond, {{{0x14, 0x30, 4}}}},
    {0x18,
     0,
     Extra::kSecond,
     {{{0x14, 0x30, 4},
       kWheelWear,
       kWheelTextures,
       kWheelSpeeds[0],
       kWheelSpeeds[1],
       {0x34, 0x61, 4},
       {0x38, 0x50, 16},
       {0x48, 0x60, 1}}}},
    {0x19, 0, Extra::kNone, {{{0x14, 0x41, 4}, {0x18, 0x30, 16}, {0x28, 0x70, 4}}}},
    {0x1A, 0, Extra::kNone, {{{0x14, 0x41, 4}, {0x18, 0x30, 16}, {0x28, 0x40, 1}}}},
    {0x1B, 0, Extra::kSecondFirst, {{{0x14, 0x41, 4}, {0x18, 0x30, 16}, {0x28, 0x40, 1}}}},
    {0x1C, 0, Extra::kNone, {{{0x14, 0x30, 4}, kWheelWear, kWheelTextures, kWheelSpeeds[0], kWheelSpeeds[1]}}},
    {0x1D,
     0,
     Extra::kNone,
     {{{0x14, 0x30, 4}, kWheelWear, kWheelTextures, kWheelSpeeds[0], kWheelSpeeds[1], {0x34, 0x50, 4}}}},
    {0x1E, 0, Extra::kNone, {{{0x14, 0x30, 4}, kWheelWear, kWheelTextures, kWheelSpeeds[0], kWheelSpeeds[1]}}},
    {0x1F, 0x01F, Extra::kNone, {{{0x14, 0x34, 12}, {0x20, 0x40, 8}}}},
    {0x20, 0, Extra::kSecond, {}},
    {0x21, 0, Extra::kNone, {{{0x14, 0x30, 8}}}},
    {0x24, 0, Extra::kShine, {}},
    {0x25, 0, Extra::kAround, {{{0x14, 0x40, 1}, {0x18, 0x34, 12}}}},
    {0x26, 0, Extra::kAround, {{{0x14, 0x3C, 1}, {0x18, 0x30, 12}}}},
    {0x28, 0, Extra::kNone, {{{0x14, 0x30, 4}}}},
    {0x29, 0, Extra::kNone, {{{0x14, 0x30, 4}}}},
    {0x2A, 0, Extra::kNone, {}},
    {0x2C, 0, Extra::kNone, {}},
    {0x2F, 0x194, Extra::kSecond, {{{0x24, 0x70, 4}}}},  // the last: the name of the smoke that comes out of it
    {0x30,
     0,
     Extra::kSecond,
     {{{0x14, 0x30, 4}, kWheelWear, kWheelTextures, kWheelSpeeds[0], kWheelSpeeds[1], {0x34, 0x50, 16}}}},
    {0x31, 0, Extra::kSecond, {}},
    {0x32, 0, Extra::kSecond, {}},
    {0x33, 0, Extra::kSecond, {}},
    {0x35, 0x035, Extra::kSecond, {}},
    {0x36, 0, Extra::kNone, {}},
    {0x37, 0, Extra::kSecond, {}},
    {0x38, 0, Extra::kSecond, {}},
    {0x39, 0, Extra::kSecond, {}},
    {0x3B, 0, Extra::kSecond, {{{0x14, 0x34, 12}}}},
    {0x3D, 0, Extra::kNone, {{{0x14, 0x30, 4}}}},
    {0x3E, 0, Extra::kAround, {{{0x14, 0x30, 4}}}},
    {0x40, 0x003, Extra::kAround, {}},
    {0x42, 0x042, Extra::kNone, {}},
};

// What is the same in every material of a kind on the Xbox, and not on the PS2.
struct Constant {
    uint8_t kind, at;
    uint32_t value;
};
constexpr uint32_t kUnset = 0x7F800001;
constexpr Constant kConstants[] = {
    {0x14, 0x18, kUnset},     {0x14, 0x1C, kUnset},     {0x14, 0x20, kUnset},     {0x2F, 0x18, kUnset},
    {0x2F, 0x1C, kUnset},     {0x2F, 0x20, kUnset},     {0x33, 0x14, 0x03020100}, {0x39, 0x14, 0x41200000},
    {0x39, 0x18, 0x41200000}, {0x39, 0x1C, 0x41200000}, {0x39, 0x20, 0x3F800000},
};
// Brakes glow by a variable of the car, whose name the material has: a pointer to the text after it.
constexpr uint32_t kGlows[] = {0x14, 0x2F}, kGlowName = 0x28, kGlowText = 0x30;
constexpr std::string_view kGlow = "brakeTemp";

const Effect& EffectOf(std::string_view name) {
    name = name.substr(0, name.rfind(".shadert"));
    for (const Effect& effect : kEffects)
        if (effect.name == name) return effect;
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

    const Effect& effect = EffectOf(image.Text(image.Follow(old + kPs2Name)));
    const auto kind = std::ranges::find(kKinds, effect.as_kind ? effect.as_kind : number, &Kind::kind);
    if (kind == std::end(kKinds)) throw Broken("a material of no known kind");
    const uint32_t textures = image.Follow(old + kPs2Textures), count = image.Get(old + kPs2Count) & 15;
    if (count > kMostTextures) throw Broken("a material of no known kind");
    // the PS2's sprocket says it has one more than it lists
    const bool named = kind->extra == Extra::kAround || kind->extra == Extra::kShine;
    std::vector<uint32_t> list;
    for (uint32_t i = 0; i < count + (count == 0 && named); ++i) list.push_back(image.Follow(textures + i * 4));
    if (named) {
        list.push_back(ByName(image, kind->extra == Extra::kAround ? kAround : kShine));
    } else if (kind->extra != Extra::kNone) {
        const uint32_t second = image.Follow(image.Follow(image.Follow(old + kPs2Second) + kSecondTextures));
        list.insert(kind->extra == Extra::kSecond ? list.end() : list.begin(), second);
    }
    const uint32_t values = image.Add(uint32_t(list.size()) * kValueSize);
    for (uint32_t i = 0; i < list.size(); ++i) {
        image.Set(values + i * kValueSize, kValueTexture);
        image.SetPointer(values + i * kValueSize + 4, list[i]);
    }

    if (effect.word || kind->word) image.Set(at + kKind, uint32_t(effect.word ? effect.word : kind->word));
    image.Set(at + kXboxEffect, effect.number);
    image.SetPointer(at + kXboxValues, values);
    for (const Copy& c : kind->copies)
        if (c.size) copy(c);
    for (const Constant& constant : kConstants)
        if (constant.kind == kind->kind) image.Set(at + constant.at, constant.value);
    if (std::ranges::find(kGlows, kind->kind) != std::end(kGlows)) {
        image.SetPointer(at + kGlowName, at + kGlowText);
        std::memcpy(image.At(at + kGlowText, uint32_t(kGlow.size())), kGlow.data(), kGlow.size());
    }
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
