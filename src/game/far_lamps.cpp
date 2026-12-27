#include "game/far_lamps.h"

#include <algorithm>

#include "game/city_parts.h"
#include "xdk/hle.h"

using namespace kernel;
using city_parts::Filled;
using city_parts::Read;
using scene::operator*;

namespace {

// props and their lamps, as light_sources.cpp has them
constexpr uint32_t kCity = 0x50715C, kParts = 0x507104, kProps = 4, kColumns = 0x4D4, kRows = 0x4D8, kCells = 0x28;
constexpr uint32_t kNextProp = 0x8, kPropKind = 0x10, kKindLamps = 0x97, kGetLamp = 0x24;
constexpr uint32_t kLampKind = 0x1C, kLampFlags = 0x22, kLit = 4;
constexpr uint32_t kLampColour = 0x60, kLampStrength = 0x6C, kLampBits = 0x80, kLampSize = 0xA4;
constexpr uint8_t kBlinksOrOneWay = 3;

constexpr uint32_t kTurns = 200;    // views until all of the city was gone over
constexpr float kLeastSize = 1.5f;  // what is smaller lights a door or a sign

std::vector<std::vector<far_lamps::Lamp>> g_cells;
uint32_t g_of = 0, g_next = 0;

}  // namespace

namespace far_lamps {

const std::vector<std::vector<Lamp>>& Step(X86Context& ctx) {
    const uint32_t city = R32(kCity), parts = R32(kParts), props = parts ? R32(parts + kProps * 4) : 0;
    const uint32_t cells = props ? R32(props + kCells) : 0;
    if (!city || !Filled(cells)) {
        g_cells.clear();
        g_of = 0;
        return g_cells;
    }
    const uint32_t count = R32(city + kColumns) * R32(city + kRows) + 1;
    if (g_of != cells || g_cells.size() != count) {
        g_cells.assign(count, {});
        g_of = cells;
        g_next = 0;
    }
    const uint32_t kept = ctx.ecx;
    for (uint32_t i = 0; i < count / kTurns + 1; i++, g_next = (g_next + 1) % count) {
        std::vector<Lamp>& cell = g_cells[g_next];
        cell.clear();
        for (uint32_t prop = R32(cells + g_next * 4); Filled(prop); prop = R32(prop + kNextProp)) {
            const int lamps = G<int8_t>(R32(prop + kPropKind) + kKindLamps);
            for (int k = 0; k < lamps; k++) {
                ctx.ecx = prop;
                const uint32_t lamp = CallGuest(ctx, R32(R32(prop) + kGetLamp), {uint32_t(k)});
                if (!lamp || !(G<uint8_t>(lamp + kLampFlags) & kLit)) continue;
                const uint32_t kind = R32(lamp + kLampKind);
                if (G<uint8_t>(kind + kLampBits) & kBlinksOrOneWay || GF(kind + kLampSize) < kLeastSize) continue;
                cell.push_back({Read(lamp), Read(kind + kLampColour) * GF(kind + kLampStrength), GF(kind + kLampSize)});
            }
        }
    }
    ctx.ecx = kept;
    return g_cells;
}

}  // namespace far_lamps
