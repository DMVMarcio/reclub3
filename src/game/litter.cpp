// The console has litter only as a few particles that a car of the race throws up from some lines along the roads. Here
// it lies there to be seen: along the edges of the pavements, which the game keeps for its people, along those lines,
// and leaves under the trees. Where each piece lies is made up from its number, so it is the same every time.
#include "game/litter.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

#include "game/city_parts.h"
#include "game/pavements.h"
#include "game/street_air.h"
#include "game/trees.h"
#include "game/weather.h"

using namespace kernel;
using namespace scene;

namespace {

// the lines along the roads that a car throws litter up from
constexpr uint32_t kLines = 0x4D6318;
constexpr uint32_t kLineCount = 0x2C, kLinePoints = 0x48, kLineList = 0x4C, kPointSize = 32, kLineSize = 8;

constexpr float kLeavesOnPavements = 0.35f;  // the part of the litter there that they are
constexpr float kSeen = 48;                  // metres from the camera
constexpr float kKept = 70;                  // metres, past which one that a car moved is back where it was
constexpr float kCell = 16;                  // metres
constexpr size_t kMostLoose = 400;
constexpr float kFalls[] = {1.0f, 1.3f, 1.6f};  // metres a second, for each kind
constexpr float kGives[] = {3.2f, 2.4f, 3.4f};  // how fast it takes on the air's speed, in a second
constexpr float kLifts[] = {1.3f, 1.9f, 1.4f};  // metres a second of air that lift it
constexpr float kWet = 2.5f;                    // times that much in rain
constexpr float kDamp = 1.6f;                   // of those times: no wind lifts them any more
constexpr float kBlown = 2.2f;                  // metres a second of wind that move one now and then
constexpr float kOften = 0.05f;                 // times a second

struct Site {
    Vec3 place;
    float half, turned;
    litter::Kind kind;
    uint8_t own;
};
struct Loose {
    Vec3 place, speed{};
    float turned, tipped = 0, spin = 0, ground;
    bool flies = false;
};

std::vector<Site> g_sites;
std::unordered_map<int64_t, std::vector<uint32_t>> g_cells;
std::unordered_map<uint32_t, Loose> g_loose;  // by the site's number
uint64_t g_city = 0;                          // which one the sites are of
std::vector<litter::Piece> g_pieces;

class Dice {
public:
    explicit Dice(uint32_t seed) : state_(seed * 2654435761u + 12345) {}
    float Roll() {  // 0 to 1
        state_ = state_ * 1664525 + 1013904223;
        uint32_t n = state_ ^ (state_ >> 15);
        return float((n * 2246822519u) >> 8) / float(1 << 24);
    }
    float Around() { return Roll() * 2 - 1; }

private:
    uint32_t state_;
};

int64_t Cell(int x, int z) { return int64_t(x) << 32 | uint32_t(z); }
int CellOf(float v) { return int(std::floor(v / kCell)); }

// 0 to 1: litter gathers in places, and leaves others clean
float Gathers(const Vec3& p) {
    const float a = std::sin(p[0] * 0.21f + 1.7f * std::sin(p[2] * 0.13f)), b = std::sin(p[2] * 0.19f + p[0] * 0.07f);
    const float n = 0.5f + 0.27f * a + 0.23f * b;
    return 0.2f + 1.3f * n * n;
}

void Put(const Vec3& place, float leaves, Dice& dice) {
    const float half = dice.Roll();
    Site site{.place = place, .turned = dice.Roll() * 6.283f, .own = uint8_t(dice.Roll() * 255)};
    if (dice.Roll() < leaves) {
        site.kind = litter::kLeaf;
        site.half = 0.055f + 0.055f * half;
    } else if (dice.Roll() < 0.22f) {
        site.kind = litter::kSheet;
        site.half = 0.14f + 0.12f * half;
    } else {
        site.kind = litter::kScrap;
        site.half = 0.04f + 0.07f * half;
    }
    g_cells[Cell(CellOf(place[0]), CellOf(place[2]))].push_back(uint32_t(g_sites.size()));
    g_sites.push_back(site);
}

void OnPavements() {
    uint32_t number = 0;
    for (const pavements::Edge& edge : pavements::Edges()) {
        Dice dice(++number * 8191u);
        const Vec3 way = edge.to - edge.from;
        const float far = std::sqrt(Dot(way, way));
        for (float at = dice.Roll(); at < far; at += 0.06f + 0.3f * dice.Roll()) {
            const Vec3 place = edge.from + way * (at / far);
            if (dice.Roll() > Gathers(place)) continue;
            // most of it by the kerb, some on the pavement and some out on the road
            const float where = dice.Roll(), far_out = dice.Roll();
            const float off = where < 0.55f   ? 0.05f + 0.45f * far_out * dice.Roll()
                              : where < 0.85f ? -2.2f * far_out
                                              : 0.5f + 5 * far_out * dice.Roll();
            Put(place + edge.out * off, kLeavesOnPavements, dice);
        }
    }
}

void OnLines(uint32_t lines) {
    const uint32_t points = R32(lines + kLinePoints), list = R32(lines + kLineList), count = R32(lines + kLineCount);
    if (!city_parts::Filled(points) || !city_parts::Filled(list) || count > 4096) return;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t line = list + i * kLineSize, first = G<uint16_t>(line);
        const Vec3 from = city_parts::Read(points + (first & 0xFFF) * kPointSize);
        const Vec3 to = city_parts::Read(points + (G<uint16_t>(line + 2) & 0xFFF) * kPointSize);
        const Vec3 way = to - from;
        const float far = std::sqrt(Dot(way, way)), wide = std::clamp(float(G<uint8_t>(line + 4)), 1.0f, 8.0f);
        if (!(far > 0.5f && far < 400)) continue;
        const Vec3 across{way[2] / far, 0, -way[0] / far};
        Dice dice(i * 131071u + 7);
        for (float at = 0; at < far; at += 0.1f + 0.35f * dice.Roll())
            Put(from + way * (at / far) + across * (dice.Around() * wide * 0.5f), first & 0x1000 ? 0.2f : 0.9f, dice);
    }
}

void UnderTrees() {
    uint32_t number = 0;
    for (const Vec3& foot : trees::Places()) {
        Dice dice(++number * 524287u);
        const int many = 40 + int(60 * dice.Roll());
        for (int i = 0; i < many; i++) {
            const float far = 0.5f + 4 * std::sqrt(dice.Roll()) * dice.Roll(), turned = dice.Roll() * 6.283f;
            Put(foot + Vec3{far * std::cos(turned), 0, far * std::sin(turned)}, 1, dice);
        }
    }
}

// the sites of the city that is loaded; false when none is
bool Know() {
    const uint64_t city = pavements::City();
    if (std::exchange(g_city, city) == city) return !g_sites.empty();
    g_sites.clear();
    g_cells.clear();
    g_loose.clear();
    if (!city) return false;
    OnPavements();
    if (const uint32_t lines = R32(kLines)) OnLines(lines);
    UnderTrees();
    return !g_sites.empty();
}

// a frame of a piece that flies
void Move(const Site& site, Loose& l, float passed) {
    const float t = weather::Seconds(), own = float(site.own);
    Vec3 air = street_air::Wake(l.place) + street_air::Wind(l.place) * 0.6f;
    // it sails to one side and the other as it falls
    air =
        air + Vec3{std::sin(t * 3.1f + own), 0.4f * std::sin(t * 4.3f + own * 2), std::cos(t * 2.7f + own * 3)} * 0.7f;
    air[1] -= kFalls[site.kind];
    l.speed = l.speed + (air - l.speed) * std::min(kGives[site.kind] * passed, 1.0f);
    l.place = l.place + l.speed * passed;
    const float fast = std::sqrt(Dot(l.speed, l.speed));
    l.turned += l.spin * fast * passed * 0.7f;
    l.tipped += l.spin * fast * passed;
    if (l.place[1] > l.ground || l.speed[1] > 0) return;
    l.place[1] = l.ground;
    l.flies = false;
    l.tipped = 0;
}

// what moves a piece that lies, or nothing
Vec3 Push(const Site& site, const Vec3& place, Dice& dice, float passed, float wet) {
    const Vec3 wake = street_air::Wake(place);
    if (const float lift = kLifts[site.kind] * wet; Dot(wake, wake) > lift * lift)
        return wake * (0.5f + 0.5f * dice.Roll()) + Vec3{dice.Around(), 0.6f + 1.4f * dice.Roll(), dice.Around()};
    if (dice.Roll() > kOften * passed || wet > kDamp) return {};
    const Vec3 wind = street_air::Wind(place);
    if (Dot(wind, wind) < kBlown * kBlown) return {};
    return wind * 0.8f + Vec3{0, 0.5f + 0.7f * dice.Roll(), 0};
}

}  // namespace

namespace litter {

const std::vector<Piece>& Step(const Vec3& viewer) {
    static Dice dice(1);
    g_pieces.clear();
    if (!Know()) return g_pieces;
    const float passed = street_air::Passed(), wet = std::lerp(1.0f, kWet, weather::Ground());
    std::erase_if(g_loose, [&](const auto& it) {
        const Vec3 to = it.second.place - viewer;
        return Dot(to, to) > kKept * kKept;
    });
    auto show = [&](const Site& s, const Vec3& place, float turned, float tipped, bool lies) {
        const Vec3 to = place - viewer;
        if (Dot(to, to) > kSeen * kSeen) return;
        const Vec3 along{std::cos(turned), 0, std::sin(turned)}, level{-along[2], 0, along[0]};
        const Vec3 across = level * std::cos(tipped) + Vec3{0, std::sin(tipped), 0};
        g_pieces.push_back({place, along, across, s.half, s.kind, s.own, lies});
    };
    const int reach = int(kSeen / kCell) + 1, x = CellOf(viewer[0]), z = CellOf(viewer[2]);
    for (int i = -reach; i <= reach; i++) {
        for (int j = -reach; j <= reach; j++) {
            auto cell = g_cells.find(Cell(x + i, z + j));
            if (cell == g_cells.end()) continue;
            for (uint32_t number : cell->second) {
                const Site& s = g_sites[number];
                if (g_loose.contains(number)) continue;
                if (const Vec3 to = s.place - viewer; std::abs(to[1]) > 25 || Dot(to, to) > kSeen * kSeen) continue;
                if (passed > 0 && g_loose.size() < kMostLoose) {
                    if (const Vec3 push = Push(s, s.place, dice, passed, wet); push[1] > 0) {
                        g_loose[number] = {.place = s.place,
                                           .speed = push,
                                           .turned = s.turned,
                                           .spin = 4 * dice.Around(),
                                           .ground = s.place[1],
                                           .flies = true};
                        continue;
                    }
                }
                show(s, s.place, s.turned, 0, true);
            }
        }
    }
    for (auto& [number, l] : g_loose) {
        const Site& s = g_sites[number];
        if (passed > 0) {
            if (l.flies) {
                Move(s, l, passed);
            } else if (const Vec3 push = Push(s, l.place, dice, passed, wet); push[1] > 0) {
                l.speed = push;
                l.flies = true;
            }
        }
        show(s, l.place, l.turned, l.tipped, !l.flies);
    }
    return g_pieces;
}

}  // namespace litter
