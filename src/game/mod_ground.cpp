#include "game/mod_ground.h"

#include <cmath>
#include <utility>

#include "game/city_parts.h"
#include "game/menus.h"
#include "modding/runtime.h"
#include "modding/solids.h"

using namespace kernel;
using modding::Dot;
using modding::operator+, modding::operator-, modding::operator*;
using modding::Vec3;

namespace {

// A hit, 0x2C bytes: what was met (0 for nothing), where, which way it faces, how far on the line, how deep its end is
// behind the face, and four numbers of the surface there, by which the game knows what it is made of
constexpr uint32_t kHitPlace = 0x4, kHitNormal = 0x10, kHitShare = 0x1C, kHitDepth = 0x20, kHitSurface = 0x24,
                   kHitSize = 0x2C;
constexpr uint32_t kWorld = 0x5580F0, kFindOne = 0x2AA2A0;
constexpr uint32_t kGround = 0x100;  // of what is looked for: the ground and the walls

bool g_city_only = false;

using city_parts::Read;
void Write(uint32_t to, const Vec3& v) {
    for (uint32_t i = 0; i < 3; i++) G<float>(to + i * 4) = v[i];
}

// objects have no surface the game knows: they are of what the city is made of below them
bool TakeSurface(X86Context& ctx, uint32_t hit, const Vec3& at) {
    ctx.esp -= 0x60;
    const uint32_t ends = ctx.esp, below = ctx.esp + 0x20;
    Write(ends, at + Vec3{0, 0.5f, 0});
    Write(ends + 12, at - Vec3{0, 400, 0});
    for (uint32_t i = 0; i < kHitSize; i += 4) W32(below + i, 0);
    const mod_ground::CityOnly city;
    const bool found =
        menus::ThisCall(ctx, kFindOne, R32(kWorld), {ends, below, 0, kGround, 0xFFFFFFFF, 1}) & 0xFF && R32(below);
    if (found) {
        W32(hit, R32(below));
        for (uint32_t i = kHitSurface; i < kHitSize; i += 4) W32(hit + i, R32(below + i));
    }
    ctx.esp += 0x60;
    return found;
}

bool Looks(uint32_t what) { return !g_city_only && what & kGround && modding::Turning(); }

// a line of two places; true when an object is before what the city has there
bool FindOn(X86Context& ctx, uint32_t ends, uint32_t hit, bool found) {
    const Vec3 from = Read(ends), to = Read(ends + 12);
    const modding::Found met = modding::FirstMet(from, to);
    if (!met.object) return false;
    if (!hit) return true;
    const bool city = found && R32(hit);
    if (city && GF(hit + kHitShare) <= met.share) return false;
    const Vec3 at = from + (to - from) * met.share;
    if (!city && !TakeSurface(ctx, hit, at)) return false;
    Write(hit + kHitPlace, at);
    Write(hit + kHitNormal, met.normal);
    G<float>(hit + kHitShare) = met.share;
    G<float>(hit + kHitDepth) = std::max(-Dot(to - at, met.normal), 0.0f);
    return true;
}

}  // namespace

namespace mod_ground {

CityOnly::CityOnly() : was_(std::exchange(g_city_only, true)) {}
CityOnly::~CityOnly() { g_city_only = was_; }

}  // namespace mod_ground

// What a line meets first: thiscall(ends, hit, but, what, -1, too), the world's +0x58
X86_EXTERN_FUNC(__imp__sub_002AA2A0);
X86_FUNC(sub_002AA2A0) {
    const uint32_t ends = R32(ctx.esp + 4), hit = R32(ctx.esp + 8), what = R32(ctx.esp + 16);
    __imp__sub_002AA2A0(ctx, base);
    if (Looks(what) && FindOn(ctx, ends, hit, ctx.eax & 0xFF)) ctx.eax = 1;
}

// The same of several lines within a ball, a car's wheels: thiscall(count, lines, middle, radius, matrix, hits, but, what,
// -1, too), the world's +0x5C. Lines and hits are lists of addresses
X86_EXTERN_FUNC(__imp__sub_002A7700);
X86_FUNC(sub_002A7700) {
    const uint32_t count = R32(ctx.esp + 4), lines = R32(ctx.esp + 8), hits = R32(ctx.esp + 24),
                   what = R32(ctx.esp + 32);
    __imp__sub_002A7700(ctx, base);
    if (!Looks(what) || !hits) return;
    bool any = ctx.eax & 0xFF;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t hit = R32(hits + i * 4);
        if (hit && FindOn(ctx, R32(lines + i * 4), hit, true)) any = true;
    }
    ctx.eax = any;
}
