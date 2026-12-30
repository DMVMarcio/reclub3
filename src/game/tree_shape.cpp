#include "game/tree_shape.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>
#include <unordered_map>

#include "game/leaf_hlsl.h"

using namespace scene;
using plants::Species;

namespace {

using tree_shape::Ball;
using tree_shape::Shape;
using tree_shape::Vertex;

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kLeast = 0.15f, kLargest = 14;  // metres of radius of what may be a crown, not a wall of leaves
constexpr size_t kMostSprays = 5000, kFewSamples = 16;
constexpr float kLayers = 2.3f;  // how many times the sprays would cover the crown's surface
constexpr float kGain = 1.5f;    // for what the leaves' shade on one another takes

struct Sample {
    Vec3 place, colour;
};

struct Dice {
    uint32_t state;
    float operator()() {
        state = state * 1664525 + 1013904223;
        uint32_t n = (state ^ (state >> 16)) * 0x7FEB352D;
        return float((n ^ (n >> 15)) & 0xFFFFFF) / 16777216;
    }
    float operator()(float low, float high) { return low + (high - low) * (*this)(); }
    Vec3 Way() {
        const float up = (*this)(-1, 1), turn = (*this)(0, 2 * kPi), out = std::sqrt(1 - up * up);
        return {out * std::cos(turn), up, out * std::sin(turn)};
    }
};

float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }
Vec3 Unit(const Vec3& v) { return v * (1 / std::max(Length(v), 1e-6f)); }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Vec3 Place(const rays::Vertex& v) { return {v.place[0], v.place[1], v.place[2]}; }
Vec3 Colour(uint32_t red_first) {
    return {float(red_first & 255) / 255, float(red_first >> 8 & 255) / 255, float(red_first >> 16 & 255) / 255};
}
uint32_t Packed(const Vec3& c) {
    const auto byte = [](float f) { return uint32_t(std::lround(std::clamp(f, 0.0f, 1.0f) * 255)); };
    return 0xFF000000 | byte(c[0]) << 16 | byte(c[1]) << 8 | byte(c[2]);
}

// points of one crown, evenly over its cards where they have leaves
std::vector<Sample> Scatter(const ray_mesh::Mesh& mesh, const std::vector<uint32_t>& triangles, const Species& species,
                            Dice& dice) {
    std::vector<Sample> samples;
    for (uint32_t t : triangles) {
        const auto& a = mesh.vertices[mesh.triangles[t]];
        const auto& b = mesh.vertices[mesh.triangles[t + 1]];
        const auto& c = mesh.vertices[mesh.triangles[t + 2]];
        const Vec3 first = Place(b) - Place(a), second = Place(c) - Place(a);
        const float area = Length(Cross(first, second)) / 2;
        if (!std::isfinite(area)) continue;
        const int count = int(std::clamp(area * 24, 6.0f, 300.0f));
        for (int i = 0; i < count; i++) {
            const float r = std::sqrt(dice()), s = r * dice(), n = r - s, q = 1 - r;
            if (!species.Leafy(q * a.uv[0] + s * b.uv[0] + n * c.uv[0], q * a.uv[1] + s * b.uv[1] + n * c.uv[1]))
                continue;
            samples.push_back({Place(a) + first * s + second * n,
                               Colour(a.colour) * q + Colour(b.colour) * s + Colour(c.colour) * n});
        }
    }
    return samples;
}

// The triangles of each crown: cards that touch, or that cross one another
std::vector<std::vector<uint32_t>> Part(const ray_mesh::Mesh& mesh, const std::vector<uint32_t>& triangles,
                                        float apart) {
    std::vector<uint32_t> parent(triangles.size());
    std::iota(parent.begin(), parent.end(), 0);
    const auto root = [&](uint32_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    std::unordered_map<uint64_t, uint32_t> at;
    for (uint32_t i = 0; i < triangles.size(); i++) {
        for (uint32_t corner = 0; corner < 3; corner++) {
            uint64_t place = 0;
            for (float f : mesh.vertices[mesh.triangles[triangles[i] + corner]].place)
                place = place * 2097169 + uint64_t(int64_t(std::lround(f * 50)) + (1 << 20));
            const auto [seen, fresh] = at.emplace(place, i);
            if (!fresh) parent[root(i)] = root(seen->second);
        }
    }
    struct Group {
        Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
        std::vector<uint32_t> triangles;
        Vec3 Middle() const { return (low + high) * 0.5f; }
        float Radius() const { return Length(high - low) / 2; }
    };
    std::unordered_map<uint32_t, Group> by_root;
    for (uint32_t i = 0; i < triangles.size(); i++) {
        Group& g = by_root[root(i)];
        g.triangles.push_back(triangles[i]);
        for (uint32_t corner = 0; corner < 3; corner++) {
            const Vec3 p = Place(mesh.vertices[mesh.triangles[triangles[i] + corner]]);
            for (size_t k = 0; k < 3; k++) g.low[k] = std::min(g.low[k], p[k]), g.high[k] = std::max(g.high[k], p[k]);
        }
    }
    std::vector<Group> groups;
    for (auto& [_, g] : by_root) groups.push_back(std::move(g));
    std::ranges::sort(groups, {}, [](const Group& g) { return g.triangles.front(); });
    for (size_t i = 0; i < groups.size(); i++) {
        for (size_t j = i + 1; j < groups.size();) {
            Group &a = groups[i], &b = groups[j];
            if (Length(a.Middle() - b.Middle()) > apart * std::max(a.Radius(), b.Radius())) {
                j++;
                continue;
            }
            for (size_t k = 0; k < 3; k++)
                a.low[k] = std::min(a.low[k], b.low[k]), a.high[k] = std::max(a.high[k], b.high[k]);
            a.triangles.insert(a.triangles.end(), b.triangles.begin(), b.triangles.end());
            groups.erase(groups.begin() + ptrdiff_t(j));
            j = i + 1;
        }
    }
    std::vector<std::vector<uint32_t>> parts;
    for (Group& g : groups) parts.push_back(std::move(g.triangles));
    return parts;
}

// across all of them, metres
float Size(const ray_mesh::Mesh& mesh, const std::vector<uint32_t>& triangles) {
    Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
    for (uint32_t t : triangles) {
        for (uint32_t c = 0; c < 3; c++) {
            const Vec3 p = Place(mesh.vertices[mesh.triangles[t + c]]);
            for (size_t k = 0; k < 3; k++) low[k] = std::min(low[k], p[k]), high[k] = std::max(high[k], p[k]);
        }
    }
    return Length(high - low);
}

// How far a crown reaches each way from its middle. Its cards say so where they are, the nearest ones in between
class Hull {
public:
    Hull(const std::vector<Sample>& samples, const Vec3& middle) {
        reach_.fill(0);
        for (const Sample& s : samples) {
            const Vec3 off = s.place - middle;
            float& reach = reach_[Cell(off)];
            reach = std::max(reach, Length(off));
        }
        for (int i = 0; i < kTurns * kRows; i++)
            if (reach_[size_t(i)] > 0) known_.push_back({Way(i), reach_[size_t(i)]});
        float squares = 0;
        for (int i = 0; i < 64; i++) {
            const float r = At(Spread(i, 64));
            squares += r * r;
        }
        mean_ = std::sqrt(squares / 64);
    }
    float At(const Vec3& way) const {
        float sum = 0, weights = 1e-9f;
        for (const auto& [other, reach] : known_) {
            const float weight = std::exp((Dot(way, other) - 1) * 14);
            sum += weight * reach;
            weights += weight;
        }
        return sum / weights;
    }
    float Mean() const { return mean_; }

    // ways evenly around
    static Vec3 Spread(int i, int count) {
        const float up = 1 - (2 * float(i) + 1) / float(count), out = std::sqrt(1 - up * up);
        const float turn = float(i) * 2.3999632f;
        return {out * std::cos(turn), up, out * std::sin(turn)};
    }

private:
    static constexpr int kTurns = 20, kRows = 10;
    static size_t Cell(const Vec3& off) {
        const float up = std::clamp(off[1] / std::max(Length(off), 1e-6f), -1.0f, 1.0f);
        const int row = std::min(int((up + 1) / 2 * kRows), kRows - 1);
        const int turn = int((std::atan2(off[2], off[0]) / (2 * kPi) + 0.5f) * kTurns) % kTurns;
        return size_t(row * kTurns + turn);
    }
    static Vec3 Way(int cell) {
        const float up = (float(cell / kTurns) + 0.5f) / kRows * 2 - 1, out = std::sqrt(1 - up * up);
        const float turn = ((float(cell % kTurns) + 0.5f) / kTurns - 0.5f) * 2 * kPi;
        return {out * std::cos(turn), up, out * std::sin(turn)};
    }
    std::array<float, kTurns * kRows> reach_;
    std::vector<std::pair<Vec3, float>> known_;
    float mean_ = 0;
};

// The light the game painted on the cards, each by the way it faces: the same as one light and the dark across from it
class Light {
public:
    Light(const std::vector<Sample>& samples, const Vec3& middle, float radius) {
        double m[4][7] = {};
        for (const Sample& s : samples) {
            const Vec3 off = (s.place - middle) * (1 / radius);
            const double row[4] = {1, off[0], off[1], off[2]};
            for (int i = 0; i < 4; i++) {
                for (int j = 0; j < 4; j++) m[i][j] += row[i] * row[j];
                for (int k = 0; k < 3; k++) m[i][4 + k] += row[i] * s.colour[size_t(k)];
            }
        }
        for (int i = 1; i < 4; i++) m[i][i] += 0.05 * double(samples.size());  // no light that the cards hardly tell
        for (int i = 0; i < 4; i++) {
            for (int r = 0; r < 4; r++) {
                if (r == i) continue;
                const double f = m[r][i] / m[i][i];
                for (int c = i; c < 7; c++) m[r][c] -= f * m[i][c];
            }
        }
        for (int i = 0; i < 4; i++)
            for (int k = 0; k < 3; k++) by_[size_t(i)][size_t(k)] = float(m[i][4 + k] / m[i][i]);
        // some have their dark side up, where the sky is
        for (size_t k = 0; k < 3; k++) by_[2][k] = std::max(by_[2][k], 0.18f * by_[0][k]);
    }
    Vec3 At(const Vec3& off) const {
        Vec3 c;
        for (size_t k = 0; k < 3; k++) {
            const float even = by_[0][k];
            c[k] = std::clamp(even + by_[1][k] * off[0] + by_[2][k] * off[1] + by_[3][k] * off[2], even * 0.7f,
                              even * 1.7f + 0.02f);
        }
        return c;
    }

private:
    std::array<Vec3, 4> by_;
};

struct Bark {
    bool there = false;
    Vec3 top{}, colour{};  // of the trunk
    float radius = 0;      // there
    float uv[2] = {}, across = 0;
};

Bark FindBark(const ray_mesh::Mesh& mesh, const std::vector<uint32_t>& triangles, const Species& species,
              const Vec3& middle, float radius) {
    Bark bark;
    // the highest of it that is under or in this crown
    float highest = -1e9f;
    std::vector<const rays::Vertex*> near_;
    for (uint32_t t : triangles) {
        for (uint32_t c = 0; c < 3; c++) {
            const rays::Vertex& v = mesh.vertices[mesh.triangles[t + c]];
            const float beside = std::hypot(v.place[0] - middle[0], v.place[2] - middle[2]);
            if (beside > radius * 0.6f || v.place[1] > middle[1] + radius) continue;
            near_.push_back(&v);
            highest = std::max(highest, v.place[1]);
        }
    }
    float count = 0;
    for (const rays::Vertex* v : near_) {
        if (v->place[1] < highest - 0.05f * radius) continue;
        bark.top = bark.top + Place(*v);
        count++;
    }
    if (!count || highest < middle[1] - 1.6f * radius) return bark;
    bark.top = bark.top * (1 / count);
    Vec3 colour{};
    for (const rays::Vertex* v : near_) colour = colour + Colour(v->colour);
    bark.colour = colour * (1 / float(near_.size()));
    for (const rays::Vertex* v : near_)
        if (v->place[1] >= highest - 0.05f * radius)
            bark.radius = std::max(bark.radius, std::hypot(v->place[0] - bark.top[0], v->place[2] - bark.top[2]));
    bark.radius = std::clamp(bark.radius, 0.012f * radius, 0.06f * radius);
    const float wide = species.bark[2] - species.bark[0], high = species.bark[3] - species.bark[1];
    bark.uv[0] = species.bark[0] + wide * 0.5f;
    bark.uv[1] = species.bark[1] + high * 0.5f;
    bark.across = 0.4f * std::min(wide, high);
    bark.there = wide > 0 && high > 0;
    return bark;
}

void AddBough(Shape& shape, const Bark& bark, const Vec3& from, const Vec3& to, float thick, float thin) {
    const Vec3 along = Unit(to - from),
               side = Unit(Cross(along, std::abs(along[1]) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0}));
    const Vec3 other = Cross(along, side);
    constexpr uint32_t kSides = 4;
    const uint32_t first = uint32_t(shape.vertices.size());
    for (uint32_t end = 0; end < 2; end++) {
        for (uint32_t i = 0; i < kSides; i++) {
            const float turn = float(i) * 2 * kPi / kSides, r = end ? thin : thick;
            const Vec3 at = (end ? to : from) + side * (r * std::cos(turn)) + other * (r * std::sin(turn));
            // darker the farther in the crown, and light from above
            const float light =
                (end ? 0.5f : 0.75f) * (0.8f + 0.2f * (side[1] * std::cos(turn) + other[1] * std::sin(turn)));
            shape.vertices.push_back({{at[0], at[1], at[2]},
                                      Packed(bark.colour * light),
                                      {bark.uv[0] + bark.across * (float(i) / kSides - 0.5f),
                                       bark.uv[1] + bark.across * (float(end) - 0.5f)},
                                      {}});
        }
    }
    for (uint32_t i = 0; i < kSides; i++) {
        const uint32_t a = first + i, b = first + (i + 1) % kSides;
        for (uint32_t v : {a, b, a + kSides, b, b + kSides, a + kSides}) shape.bark.push_back(v);
    }
}

struct Spray {
    Vec3 middle, stem, side;
    float size;
    Vec3 low, high;  // colours of its two ends
    uint32_t cell;
};

struct Crown {
    Vec3 middle;
    float radius;
    std::vector<Spray> sprays;
};

// Sprays stand on lumps that lie all around, as boughs carry them: smooth all over, a crown is a topiary's
Crown Fill(Shape& shape, const std::vector<Sample>& samples, const ray_mesh::Mesh& mesh,
           const std::vector<uint32_t>& bark_triangles, const Species& species, Dice& dice) {
    Vec3 low = samples.front().place, high = low;
    for (const Sample& s : samples)
        for (size_t k = 0; k < 3; k++) low[k] = std::min(low[k], s.place[k]), high[k] = std::max(high[k], s.place[k]);
    Crown crown{(low + high) * 0.5f, 0, {}};
    const Hull hull(samples, crown.middle);
    const float mean = crown.radius = hull.Mean();
    const Light light(samples, crown.middle, mean);

    const float surface = 4 * kPi * mean * mean;
    float size = species.size * std::clamp(0.095f * mean, 0.05f, 0.29f);
    const float wanted = surface * kLayers / (size * size);
    const int count = int(std::clamp(wanted, 60.0f, float(kMostSprays)));
    size *= std::sqrt(std::max(wanted / float(count), 1.0f));

    const int lumps = std::clamp(count / 40, 7, 56);
    const float lump = 2.1f * mean / std::sqrt(float(lumps));
    struct Lump {
        Vec3 way, middle;
        float radius;
    };
    std::vector<Lump> at;
    for (int i = 0; i < lumps; i++) {
        const Vec3 way = Unit(Hull::Spread(i, lumps) + dice.Way() * 0.22f);
        const float radius = lump * dice(0.75f, 1.2f);
        const float out = std::max(hull.At(way) * dice(0.9f, 1.04f) - radius * 0.8f, 0.15f * mean);
        at.push_back({way, crown.middle + way * out, radius});
    }
    for (size_t i = at.size(); i > 1; i--) std::swap(at[i - 1], at[std::min(size_t(dice() * float(i)), i - 1)]);

    if (const Bark bark = FindBark(mesh, bark_triangles, species, crown.middle, mean); bark.there && mean > 0.7f) {
        const Vec3 fork = bark.top * 0.35f + crown.middle * 0.65f;
        AddBough(shape, bark, bark.top, fork, bark.radius, bark.radius * 0.7f);
        for (int i = 0; i < lumps; i += std::max(lumps / 14, 1)) {
            const Vec3 from = bark.top + (fork - bark.top) * dice(0.1f, 1);
            AddBough(shape, bark, from, at[size_t(i)].middle, bark.radius * dice(0.35f, 0.55f), bark.radius * 0.1f);
        }
    }

    const uint32_t kind = uint32_t(species.leaf);
    for (int i = 0; i < count; i++) {
        // one lump after the other, so that the first few sprays lie all around too
        const Lump& on = at[size_t(i % lumps)];
        const bool inner = i % 9 == 8;  // so that no sky shows through the middle
        Vec3 way = Unit(dice.Way() + on.way * 0.75f);
        Vec3 place = inner ? crown.middle + on.way * (hull.At(on.way) * dice(0.15f, 0.6f)) + way * (0.4f * on.radius)
                           : on.middle + way * (on.radius * std::sqrt(dice(0.35f, 1)));
        Vec3 off = place - crown.middle;
        const float most = hull.At(Unit(off)) * 1.04f, away = Length(off);
        if (away > most) off = off * (most / away), place = crown.middle + off;

        Spray s{.middle = place,
                .size = size * dice(0.75f, 1.25f),
                .cell = kind * kSprayCells + uint32_t(dice() * kSprayCells)};
        // it reaches outward and hangs a little; its leaves face the sky and the outside
        const Vec3 outward = Unit(off);
        s.stem = Unit(outward * 0.75f + way * 0.45f + dice.Way() * 0.7f + Vec3{0, -0.18f, 0});
        const Vec3 face = Unit(outward * 0.55f + Vec3{0, 0.6f, 0} + dice.Way() * 0.75f);
        s.side = Unit(Cross(s.stem, face));

        const float depth = std::clamp(away / std::max(most, 1e-3f), 0.0f, 1.0f);
        float shade = 0.4f + 0.75f * depth * depth;                          // light is lost on the way in
        shade *= 0.85f + 0.27f * Dot(way, Unit(on.way + Vec3{0, 0.8f, 0}));  // the lump's own round shape
        shade *= 0.95f + 0.13f * outward[1];
        const uint32_t p =
            species.pigments[std::min(size_t(dice() * float(species.pigments.size())), species.pigments.size() - 1)];
        const Vec3 one{float(p >> 16 & 255) / 255, float(p >> 8 & 255) / 255, float(p & 255) / 255};
        static_assert(kSprayMean > 0);
        const Vec3 lit = light.At(off * (1 / mean));
        for (size_t k = 0; k < 3; k++) {
            const float c = one[k] * lit[k] * shade * kGain / kSprayMean;
            s.low[k] = c * 0.75f, s.high[k] = c * 1.2f;
        }
        crown.sprays.push_back(s);
    }
    return crown;
}

void AddSpray(Shape& shape, const Spray& s, float order) {
    static constexpr float kCorners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (const auto& [x, y] : kCorners) {
        const Vec3 from = s.side * (x * s.size * 0.9f) + s.stem * (y * s.size), at = s.middle + from;
        const auto part = [](float f) { return int16_t(std::lround(std::clamp(f, -1.0f, 1.0f) * 32767)); };
        shape.vertices.push_back({{at[0], at[1], at[2]},
                                  Packed(y < 0 ? s.low : s.high),
                                  {kSprayUv + x, kSprayUv + 4 * float(s.cell) + y},
                                  {part(from[0] / tree_shape::kReach), part(from[1] / tree_shape::kReach),
                                   part(from[2] / tree_shape::kReach), part(order)}});
    }
    shape.sprays.push_back(s.middle);
}

}  // namespace

namespace tree_shape {

Shape Make(const ray_mesh::Mesh& mesh, const Species& species, uint32_t seed) {
    Shape shape;
    Dice dice{seed};
    std::vector<uint32_t> kept, leaves;
    for (uint32_t t = 0; t + 2 < mesh.triangles.size(); t += 3) {
        float u = 0, v = 0;
        for (uint32_t c = 0; c < 3; c++) {
            u += mesh.vertices[mesh.triangles[t + c]].uv[0] / 3;
            v += mesh.vertices[mesh.triangles[t + c]].uv[1] / 3;
        }
        (species.Bark(u, v) ? kept : leaves).push_back(t);
    }
    const std::vector<uint32_t> bark = kept;
    std::vector<Crown> crowns;
    constexpr float kApart = 0.6f, kClose = 0.25f;  // radii between the middles of one crown's cards
    std::vector<std::vector<uint32_t>> parts;
    for (std::vector<uint32_t>& part : Part(mesh, leaves, kApart)) {
        // trees that stand as close as a wood's
        if (Size(mesh, part) > 2 * kLargest) {
            for (std::vector<uint32_t>& one : Part(mesh, part, kClose)) parts.push_back(std::move(one));
        } else {
            parts.push_back(std::move(part));
        }
    }
    for (const std::vector<uint32_t>& part : parts) {
        const std::vector<Sample> samples = Scatter(mesh, part, species, dice);
        Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
        for (const Sample& s : samples)
            for (size_t k = 0; k < 3; k++)
                low[k] = std::min(low[k], s.place[k]), high[k] = std::max(high[k], s.place[k]);
        const float radius = samples.empty() ? 0 : Length(high - low) / 2;
        const bool crown = samples.size() >= kFewSamples && radius > kLeast && radius < kLargest;
        if (crown && species.leaf != plants::Leaf::Frond) {
            crowns.push_back(Fill(shape, samples, mesh, bark, species, dice));
            shape.crowns.push_back({crowns.back().middle, crowns.back().radius});
        } else {
            kept.insert(kept.end(), part.begin(), part.end());
            if (crown) shape.crowns.push_back({(low + high) * 0.5f, radius});
        }
    }
    if (crowns.empty()) return shape;

    for (uint32_t t : kept) {
        for (uint32_t c = 0; c < 3; c++) {
            const rays::Vertex& v = mesh.vertices[mesh.triangles[t + c]];
            shape.bark.push_back(uint32_t(shape.vertices.size()));
            const uint32_t colour = (v.colour & 0xFF00FF00) | (v.colour & 255) << 16 | (v.colour >> 16 & 255);
            shape.vertices.push_back({{v.place[0], v.place[1], v.place[2]}, colour, {v.uv[0], v.uv[1]}, {}});
        }
    }
    // all crowns' together, in the order they are left out by
    size_t most = 0;
    for (const Crown& c : crowns) most = std::max(most, c.sprays.size());
    for (size_t i = 0; i < most; i++)
        for (const Crown& c : crowns)
            if (i < c.sprays.size()) AddSpray(shape, c.sprays[i], (float(i) + 0.5f) / float(c.sprays.size()));
    return shape;
}

}  // namespace tree_shape
