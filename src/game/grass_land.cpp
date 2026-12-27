#include "game/grass_land.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <future>
#include <unordered_map>
#include <utility>
#include <vector>

#include "gpu/shaders.h"
#include "kernel/kernel.h"

namespace grass_land {

struct Mask {
    int w = 0, h = 0;         // in blocks of 4 x 4 pixels
    std::vector<bool> green;  // empty when it has too little
};

namespace {

constexpr uint32_t kDxt1 = 0xC, kDxt3 = 0xE, kDxt5 = 0xF;
constexpr uint32_t kHashed = 4096;  // bytes that tell pictures apart, as the city's addresses are used again
constexpr float kLeast = 0.2f;      // of a picture, green
constexpr int kAround = 2;          // blocks on each side of one that tell its colour, as single blades are of any
constexpr float kFlat = 0.6f;       // of a face's direction upwards
constexpr float kTile = 32;         // metres
constexpr float kMoved = 8;         // metres from the middle of a map to where the next is made

struct Triangle {
    Corner corners[3];
    std::shared_ptr<const Mask> mask;
};
struct City {
    std::unordered_map<int64_t, std::vector<uint32_t>> tiles;
    std::vector<Triangle> triangles;
};
struct Built {
    std::vector<float> heights;  // empty when there is no grass
    Area area{};
    float middle[2] = {1e9f, 1e9f};
    std::shared_ptr<const City> of;
};

std::unordered_map<uint64_t, std::shared_ptr<const Mask>> g_masks;
std::shared_ptr<City> g_taking;
std::shared_ptr<const City> g_city;
std::future<Built> g_work;
Built g_built;
gpu::Picture* g_picture = nullptr;
bool g_shown = false;  // g_picture is of g_built

int Tile(float at) { return int(std::floor(at / kTile)); }
int64_t Key(int x, int z) { return int64_t(x) << 32 | uint32_t(z); }

// lawns are a dull green, with little blue; walls and water that are green have more of it
bool Green(const std::array<float, 3>& c) {
    return c[1] > 24 && c[1] < 135 && c[1] > c[0] * 1.02f && c[2] < c[1] * 0.8f;
}

std::array<float, 3> Middle(const uint8_t* block) {
    std::array<float, 3> out{};
    const int first = block[0] | block[1] << 8, second = block[2] | block[3] << 8;
    float share = 0;  // of the second colour
    for (int i = 0; i < 16; i++) {
        constexpr float kShares[] = {0, 1, 1 / 3.0f, 2 / 3.0f};
        share += kShares[block[4 + i / 4] >> (i % 4 * 2) & 3] / 16;
    }
    const float weights[] = {1 - share, share};
    for (int i = 0; i < 2; i++) {
        const int c = i ? second : first;
        out[0] += weights[i] * float(c >> 11) * 255 / 31;
        out[1] += weights[i] * float(c >> 5 & 63) * 255 / 63;
        out[2] += weights[i] * float(c & 31) * 255 / 31;
    }
    return out;
}

std::shared_ptr<const Mask> Make(const uint8_t* from, uint32_t format, int w, int h) {
    auto mask = std::make_shared<Mask>();
    const size_t bytes = format == kDxt1 ? 8 : 16;
    std::vector<std::array<float, 3>> colours(size_t(w) * size_t(h));
    for (auto& c : colours) c = Middle(from + bytes - 8), from += bytes;
    std::vector<bool> green(colours.size());
    size_t many = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            std::array<float, 3> sum{};
            for (int j = -kAround; j <= kAround; j++)
                for (int i = -kAround; i <= kAround; i++)
                    for (size_t k = 0; k < 3; k++)
                        sum[k] += colours[size_t((y + j + 2 * h) % h * w + (x + i + 2 * w) % w)][k] /
                                  float((2 * kAround + 1) * (2 * kAround + 1));
            many += green[size_t(y * w + x)] = Green(sum);
        }
    }
    if (float(many) < kLeast * float(green.size())) return nullptr;
    mask->w = w;
    mask->h = h;
    mask->green = std::move(green);
    return mask;
}

void Lay(const Triangle& t, Built& out) {
    const Corner(&c)[3] = t.corners;
    float low[2], high[2];
    for (int k = 0; k < 2; k++) {
        const float a = c[0].place[k * 2], b = c[1].place[k * 2], d = c[2].place[k * 2];
        low[k] = (std::min({a, b, d}) - out.area.corner[k]) / kPlace;
        high[k] = (std::max({a, b, d}) - out.area.corner[k]) / kPlace;
    }
    const float x1 = c[1].place[0] - c[0].place[0], z1 = c[1].place[2] - c[0].place[2],
                x2 = c[2].place[0] - c[0].place[0], z2 = c[2].place[2] - c[0].place[2], turn = x1 * z2 - x2 * z1;
    if (std::abs(turn) < 1e-5f) return;
    for (int z = std::max(int(low[1]), 0); z <= std::min(int(high[1]), kSide - 1); z++) {
        for (int x = std::max(int(low[0]), 0); x <= std::min(int(high[0]), kSide - 1); x++) {
            const float px = out.area.corner[0] + (float(x) + 0.5f) * kPlace - c[0].place[0],
                        pz = out.area.corner[1] + (float(z) + 0.5f) * kPlace - c[0].place[2];
            const float s = (px * z2 - x2 * pz) / turn, r = (x1 * pz - px * z1) / turn;
            if (s < 0 || r < 0 || s + r > 1) continue;
            auto at = [&](auto&& of) { return of(c[0]) * (1 - s - r) + of(c[1]) * s + of(c[2]) * r; };
            const float u = at([](const Corner& k) { return k.uv[0]; }),
                        v = at([](const Corner& k) { return k.uv[1]; });
            const int bx = std::clamp(int((u - std::floor(u)) * float(t.mask->w)), 0, t.mask->w - 1),
                      by = std::clamp(int((v - std::floor(v)) * float(t.mask->h)), 0, t.mask->h - 1);
            if (!t.mask->green[size_t(by * t.mask->w + bx)]) continue;
            float& to = out.heights[size_t(z * kSide + x)];
            to = std::max(to, at([](const Corner& k) { return k.place[1]; }));
        }
    }
}

Built Build(const std::shared_ptr<const City>& city, float x, float z) {
    Built out{.middle = {x, z}, .of = city};
    std::vector<uint32_t> near;
    constexpr float kHalf = kSide * kPlace / 2;
    for (int i = Tile(x - kHalf); i <= Tile(x + kHalf); i++) {
        for (int j = Tile(z - kHalf); j <= Tile(z + kHalf); j++) {
            if (auto it = city->tiles.find(Key(i, j)); it != city->tiles.end())
                near.insert(near.end(), it->second.begin(), it->second.end());
        }
    }
    if (near.empty()) return out;
    std::ranges::sort(near);
    near.erase(std::ranges::unique(near).begin(), near.end());
    out.area = {{std::floor((x - kHalf) / kPlace) * kPlace, std::floor((z - kHalf) / kPlace) * kPlace}};
    out.heights.assign(size_t(kSide) * kSide, kNone);
    for (uint32_t i : near) Lay(city->triangles[i], out);
    return out;
}

}  // namespace

void Begin() {
    g_taking = std::make_shared<City>();
    g_city.reset();
    g_masks.clear();
    g_built = {};
}

std::shared_ptr<const Mask> Of(const gpu::State& state) {
    gpu::TextureDesc d;
    if (!state.textures[0] || !gpu::DescribeStage(state, 0, d) || d.cube || d.depth > 1) return nullptr;
    if (d.format != kDxt1 && d.format != kDxt3 && d.format != kDxt5) return nullptr;
    const auto* from = static_cast<const uint8_t*>(kernel::HostPtr(d.data));
    const uint32_t w = d.width / 4, h = d.height / 4, size = w * h * (d.format == kDxt1 ? 8 : 16);
    if (!from || !w || !h || gpu::LevelSize(d, 0) < size) return nullptr;
    auto [it, made] = g_masks.try_emplace(gpu::Hash(from, std::min(size, kHashed), d.data));
    if (made) it->second = Make(from, d.format, int(w), int(h));
    return it->second;
}

void Add(const std::shared_ptr<const Mask>& mask, const Corner (&corners)[3]) {
    if (!g_taking) return;
    float a[3], b[3];
    for (int k = 0; k < 3; k++) {
        a[k] = corners[1].place[k] - corners[0].place[k];
        b[k] = corners[2].place[k] - corners[0].place[k];
    }
    const float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    if (!(std::abs(y) > kFlat * std::sqrt(x * x + y * y + z * z))) return;
    Triangle t{.mask = mask};
    std::ranges::copy(corners, t.corners);
    const uint32_t id = uint32_t(g_taking->triangles.size());
    g_taking->triangles.push_back(std::move(t));
    auto range = [&](int k) {
        auto [low, high] = std::minmax({corners[0].place[k], corners[1].place[k], corners[2].place[k]});
        return std::pair{Tile(low), Tile(high)};
    };
    const auto [x0, x1] = range(0);
    const auto [z0, z1] = range(2);
    for (int i = x0; i <= x1; i++)
        for (int j = z0; j <= z1; j++) g_taking->tiles[Key(i, j)].push_back(id);
}

void End() {
    g_city = std::exchange(g_taking, nullptr);
    g_masks.clear();
}

gpu::Picture* Map(gpu::RenderContext& context, const float at[2], Area& area) {
    if (!g_city) return nullptr;
    if (g_work.valid() && g_work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        Built built = g_work.get();
        if (built.of == g_city) {
            g_built = std::move(built);
            g_shown = false;
        }
    }
    if (std::hypot(at[0] - g_built.middle[0], at[1] - g_built.middle[1]) > kMoved && !g_work.valid())
        g_work = std::async(std::launch::async, Build, g_city, at[0], at[1]);
    if (g_built.heights.empty()) return nullptr;
    if (!g_shown) {
        if (g_picture) context.ReleasePicture(g_picture);
        g_picture = context.MakePicture(kSide, kSide, DXGI_FORMAT_R32_FLOAT, g_built.heights.data(), kSide * 4);
        g_shown = true;
    }
    area = g_built.area;
    return g_picture;
}

void Reset() {
    g_picture = nullptr;
    g_shown = false;
}

}  // namespace grass_land
