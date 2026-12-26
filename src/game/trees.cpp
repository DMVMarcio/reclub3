// Trees stand still on the console. Here the wind leans each a little from its foot, more in a gust, and turns its
// leaves: the object's own axes are bent while the game draws it.
#include "game/trees.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "common/effects.h"
#include "game/city_parts.h"
#include "game/street_air.h"
#include "game/weather.h"

using namespace kernel;
using scene::Vec3;

namespace {

constexpr uint32_t kSolidProp = 0x4640B8;                                  // the vtable of those that can be hit
constexpr uint32_t kPropKind = 0x10, kPropAxes = 0x24, kPropPlace = 0x48;  // its axes as three rows
constexpr uint32_t kKindName = 0xC;
constexpr float kLean = 0.011f, kSwing = 0.007f, kTurn = 0.022f;  // of its height, for each metre a second of wind

// "s_prop_alpha_tree_01x", "t_prop_tree_syc_01x", ...
bool IsTree(uint32_t prop) {
    if (R32(prop) != kSolidProp) return false;
    const uint32_t name = R32(R32(prop + kPropKind) + kKindName);
    return name && std::string_view(&G<char>(name)).find("_tree") != std::string_view::npos;
}

}  // namespace

namespace trees {

std::vector<Vec3> Places() {
    std::vector<Vec3> out;
    city_parts::ForEachProp([&](uint32_t prop) {
        if (IsTree(prop)) out.push_back(city_parts::Read(prop + kPropPlace));
    });
    return out;
}

}  // namespace trees

// Draws a prop: thiscall(phase)
X86_EXTERN_FUNC(__imp__sub_0019A440);
X86_FUNC(sub_0019A440) {
    const uint32_t prop = ctx.ecx;
    using Axes = std::array<float, 9>;
    // one that a car knocked down lies where it is
    if (!effects::g_trees || !IsTree(prop) || G<float>(prop + kPropAxes + 4 * 4) < 0.9f)
        return __imp__sub_0019A440(ctx, base);
    Axes& axes = G<Axes>(prop + kPropAxes);
    const Axes still = axes;
    const Vec3 place = city_parts::Read(prop + kPropPlace), wind = street_air::Wind(place);
    const float strength = std::sqrt(scene::Dot(wind, wind)), t = weather::Seconds();
    const float own = place[0] * 0.7f + place[2] * 1.3f;  // no two swing together
    const float lean = kLean + kSwing * (std::sin(t * 1.9f + own) + 0.5f * std::sin(t * 3.7f + own * 2.1f));
    axes[3] += wind[0] * lean - wind[2] * kSwing * 0.6f * std::sin(t * 1.3f + own);
    axes[5] += wind[2] * lean + wind[0] * kSwing * 0.6f * std::sin(t * 1.3f + own);
    const float turn = kTurn * strength * 0.5f * (std::sin(t * 2.6f + own * 1.7f) + 0.4f * std::sin(t * 6.1f + own));
    for (size_t i = 0; i < 3; i++) {
        axes[i] = still[i] + still[6 + i] * turn;
        axes[6 + i] = still[6 + i] - still[i] * turn;
    }
    __imp__sub_0019A440(ctx, base);
    axes = still;
}
