#include "game/pavements.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "game/city_parts.h"

using namespace kernel;
using namespace scene;

namespace {

// The current pedestrian area owns the pavement data. The game's cached pointer at 0x538934
// survives teardown and may still point into the previous city when this mode starts without pedestrians.
constexpr uint32_t kPedestrianArea = 0x53891C;
constexpr uint32_t kCorners = 0x4, kPolygons = 0xC, kPolygonCount = 0x10;
constexpr uint32_t kCornerSize = 12, kPolygonSize = 40, kMostSides = 8;  // a polygon begins with its corners' numbers
constexpr uint32_t kSides = 0x20, kKind = 0x22;                          // bytes of a polygon
constexpr uint8_t kPlain = 0;                                            // the others are crossings

std::vector<pavements::Edge> g_edges;
uint64_t g_city = 0;

uint32_t LivePavements() {
    const uint32_t owner = R32(kPedestrianArea);
    return owner ? R32(owner) : 0;
}

uint64_t CityKey(uint32_t at) {
    const uint32_t corners = at ? R32(at + kCorners) : 0;
    if (!city_parts::Filled(corners) || !city_parts::Filled(R32(at + kPolygons))) return 0;
    return uint64_t(R32(corners)) << 32 | uint64_t(R32(corners + 8) & 0xFFFF) << 16 | G<uint16_t>(at + kPolygonCount);
}

void Find(uint32_t pavements) {
    const uint32_t corners = R32(pavements + kCorners), first = R32(pavements + kPolygons);
    const uint32_t count = G<uint16_t>(pavements + kPolygonCount);
    auto corner = [&](uint16_t number) { return city_parts::Read(corners + number * kCornerSize); };
    auto each = [&](auto&& edge) {
        for (uint32_t polygon = first; polygon < first + count * kPolygonSize; polygon += kPolygonSize) {
            const uint32_t sides = std::min<uint32_t>(G<uint8_t>(polygon + kSides), kMostSides);
            Vec3 middle{};
            for (uint32_t i = 0; i < sides; i++)
                middle = middle + corner(G<uint16_t>(polygon + i * 2)) * (1 / float(sides));
            for (uint32_t i = 0; i < sides; i++)
                edge(polygon, middle, G<uint16_t>(polygon + i * 2), G<uint16_t>(polygon + (i + 1) % sides * 2));
        }
    };
    std::set<std::pair<uint16_t, uint16_t>> once, shared;
    each([&](uint32_t, const Vec3&, uint16_t a, uint16_t b) {
        const std::pair<uint16_t, uint16_t> both = std::minmax(a, b);
        if (!once.insert(both).second) shared.insert(both);
    });
    each([&](uint32_t polygon, const Vec3& middle, uint16_t a, uint16_t b) {
        if (G<uint8_t>(polygon + kKind) != kPlain || shared.contains(std::minmax(a, b))) return;
        const Vec3 from = corner(a), to = corner(b), way = to - from;
        const float far = std::sqrt(way[0] * way[0] + way[2] * way[2]);
        if (!(far > 0.5f)) return;
        Vec3 out{way[2] / far, 0, -way[0] / far};
        if (Dot(out, middle - from) > 0) out = out * -1;
        g_edges.push_back({from, to, out});
    });
}

}  // namespace

namespace pavements {

uint64_t City() { return CityKey(LivePavements()); }

const std::vector<Edge>& Edges() {
    const uint32_t at = LivePavements();
    if (const uint64_t city = CityKey(at); std::exchange(g_city, city) != city) {
        g_edges.clear();
        if (city) Find(at);
    }
    return g_edges;
}

}  // namespace pavements
