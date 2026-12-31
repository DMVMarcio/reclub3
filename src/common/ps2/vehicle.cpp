#include "common/ps2/vehicle.h"

#include <algorithm>
#include <cstring>
#include <set>

#include "common/ps2/image.h"
#include "common/ps2/material.h"
#include "common/ps2/mesh.h"
#include "common/ps2/picture.h"

// Most of a vehicle is the same on both consoles: how it drives, its bones, what it hits. So its picture of memory
// stays as it is, and only the pieces that differ are written again, over the old ones or after everything. Found by
// comparing the 282 files that both discs have.
namespace ps2 {
namespace {

constexpr uint32_t kPs2Version = 0x0038E030, kXboxVersion = 0x0038D030;

// In the root: the vehicle itself, whose size on the PS2 is 0x3890.
constexpr uint32_t kVehicle = 0x08, kVehicleSize = 0x3890;
constexpr uint32_t kDrawn = 0xD8;        // pointer to its model
constexpr uint32_t kWheels = 0x3168;     // pointer to four sets of places, 0x60 bytes each
constexpr uint32_t kWheelSets = 0x3170;  // how many
constexpr uint32_t kMoreMaterials =
    0x3868;  // pointer to those that are not the model's: glass that distorts, the rider

// In the model: the materials, then the meshes of each of four distances.
constexpr uint32_t kMaterials = 0x08, kDistances = 0x10, kDistanceCount = 4;
constexpr uint32_t kMostMeshes = 4096;

// The PS2 begins what its vector units read at multiples of 16 and the Xbox does not, so that these spans lie a bit
// earlier there. In bytes from the vehicle's start: where on the Xbox, where on the PS2.
struct Span {
    uint32_t to, from, size;
};
constexpr Span kSpans[] = {
    {0x0004, 0x0000, 0x001C},  // the class goes before, not after
    {0x038C, 0x0390, 0x0060},  // where a motorcycle's fork turns
    {0x1590, 0x1594, 0x0004},  // the part of the chain; the PS2's has one more
    {0x176C, 0x1770, 0x1FA8},  // matrices, and all that follows
    {0x3804, 0x3810, 0x0080},
};
constexpr uint32_t kChain = 0x1594;                   // no second part of it on the Xbox
constexpr uint32_t kSprocket[] = {0xBE, 0xC0, 0xC2};  // 16 bits each: its parts, which the Xbox does not turn
// Five effects of 0x30 bytes, not begun on the PS2: what the Xbox's files hold.
constexpr uint32_t kEffects = 0x3714, kEffectCount = 5, kEffectSize = 0x30;

void ConvertBody(Image& image, uint32_t at) {
    std::vector<uint8_t> old(image.At(at, kVehicleSize), image.At(at, kVehicleSize) + kVehicleSize);
    image.Set(at, 0u);
    for (const Span& span : kSpans) std::memcpy(image.At(at + span.to, span.size), old.data() + span.from, span.size);
    image.Set(at + kChain, 0xFFFFFFFFu);
    for (const uint32_t part : kSprocket) image.Set(at + part, uint16_t(0xFFFF));
    std::memset(image.At(at + kEffects, kEffectCount * kEffectSize), 0, kEffectCount * kEffectSize);
    for (uint32_t i = 0; i < kEffectCount; ++i) {
        image.Set(at + kEffects + i * kEffectSize + 0x1C, 0x01010001u);
        image.Set(at + kEffects + i * kEffectSize + 0x20, 0x00000101u);
    }
}

// Each set: two numbers, then 18 more, which the PS2 begins at a multiple of 16.
void ConvertWheels(Image& image, uint32_t at, uint32_t sets) {
    constexpr uint32_t kPs2 = 0x60, kXbox = 0x50, kFirst = 8, kRest = 0x48, kRestAt = 0x10;
    if (sets > 16) throw Broken("a vehicle of no known kind");
    for (uint32_t i = 0; i < sets; ++i) {
        std::memmove(image.At(at + i * kXbox, kFirst), image.At(at + i * kPs2, kFirst), kFirst);
        std::memmove(image.At(at + i * kXbox + kFirst, kRest), image.At(at + i * kPs2 + kRestAt, kRest), kRest);
    }
}

void ConvertModel(Image& image, uint32_t at) {
    ConvertMaterials(image, image.Follow(at + kMaterials));

    std::set<uint32_t> meshes;
    for (uint32_t i = 0; i < kDistanceCount; ++i) {
        if (!image.Get(at + kDistances + i * 4)) continue;
        const uint32_t distance = image.Follow(at + kDistances + i * 4), parts = image.Get(distance);
        image.Set(distance, image.Get(distance + 4));  // the class goes first on the Xbox
        image.Set(distance + 4, parts);
        if ((parts >> 16) > kMostMeshes) throw Broken("a vehicle of no known kind");
        const uint32_t first = image.Follow(distance + 8);
        for (uint32_t k = 0; k < parts >> 16; ++k)
            if (image.Get(first + k * 4)) meshes.insert(image.Follow(first + k * 4));
    }
    for (const uint32_t mesh : meshes) ConvertMesh(image, mesh);
}

}  // namespace

std::vector<uint8_t> ConvertVehicle(const std::vector<uint8_t>& file) {
    Image image(file);
    if (image.Version() != kPs2Version) throw Broken("not a vehicle");
    const uint32_t vehicle = image.Follow(kVehicle);
    const uint32_t wheels = image.Follow(vehicle + kWheels), sets = image.Get(vehicle + kWheelSets);

    // before anything is written, for a texture is known by its class alone
    std::vector<uint32_t> textures;
    for (uint32_t at = 0; at < image.Size(); at += 4)
        if (IsTexture(image, at)) textures.push_back(at);

    ConvertModel(image, image.Follow(vehicle + kDrawn));
    ConvertMaterials(image, image.Follow(vehicle + kMoreMaterials));
    for (const uint32_t texture : textures) ConvertTexture(image, texture);
    ConvertWheels(image, wheels, sets);
    ConvertBody(image, vehicle);
    return image.File(kXboxVersion);
}

}  // namespace ps2
