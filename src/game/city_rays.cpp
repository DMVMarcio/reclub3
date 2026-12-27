#include "game/city_rays.h"

#include "game/city_parts.h"
#include "game/menus.h"

using namespace kernel;
using scene::Vec3;

namespace city_rays {

namespace {

constexpr uint32_t kWorld = 0x5580F0, kFind = 0x58;  // [[[kWorld]] + kFind]: thiscall(ends, hit, but, what, -1, too)
constexpr uint32_t kHitPlace = 0x4, kHitNormal = 0x10, kHitSize = 0x2C;

}  // namespace

std::optional<Hit> Between(X86Context& ctx, const Vec3& from, const Vec3& to, const Filter& filter) {
    ctx.esp -= 0x60;
    const uint32_t ends = ctx.esp, hit = ctx.esp + 0x20;
    for (uint32_t i = 0; i < 3; i++) G<float>(ends + i * 4) = from[i], G<float>(ends + 12 + i * 4) = to[i];
    for (uint32_t i = 0; i < kHitSize; i += 4) W32(hit + i, 0);
    const uint32_t world = R32(kWorld);
    const bool found = menus::ThisCall(ctx, R32(R32(world) + kFind), world,
                                       {ends, hit, filter.but, filter.what, 0xFFFFFFFF, filter.too}) &
                       0xFF;
    const Hit out{city_parts::Read(hit + kHitPlace), city_parts::Read(hit + kHitNormal)};
    ctx.esp += 0x60;
    return found ? std::optional(out) : std::nullopt;
}

}  // namespace city_rays
