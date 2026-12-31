#include "game/gauges.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <future>
#include <iterator>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/hud.h"
#include "game/guest_texture.h"
#include "gpu/shaders.h"
#include "gpu/texture.h"
#include "menu/gauge_art.h"
#include "menu/sheet_art.h"
#include "xdk/hle.h"

using namespace kernel;
using gauge_art::Gauge;

namespace {

// the game's pictures of them, bottom row first, by the hash of their pixels
struct Original {
    uint64_t hash;
    Gauge gauge;
};
constexpr Original kOriginals[] = {
    {0x8656A3E5B4637B8A, Gauge::Speed175},
    {0x518848F8E7AA0D48, Gauge::Speed200},
    {0x40414E6F7E948E26, Gauge::Speed250},
    {0x88F473037B145A33, Gauge::Revs6},
    {0xDCAB372652613821, Gauge::Revs9},
    {0x8FB38E1746604179, Gauge::Revs10},
    {0xF12859D9718990E0, Gauge::Revs16},
    {0x4C5D20EDD89D001D, Gauge::Map},
    {0xCC5955A65FAF00EC, Gauge::Bars},
    {0, Gauge::Damage},  // not looked up: its game function hands it out, see sub_000D5BF0
};
constexpr uint32_t kPalette8 = 0x0B;
// where the player's colour is alone, at its brightest, from the top: the face, a lamp, and the mark of the north. The
// bars have none, their draws tell their colour
constexpr std::array<uint32_t, 2> kSpeedColored = {52, 64}, kRevsColored = {111, 78}, kMapColored = {185, 10};

constexpr int kFinest = 8 * gauge_art::kSide;  // pixels both ways
std::atomic<uint32_t> g_height = 480;
std::atomic<int64_t> g_height_seen_ms = 0;

int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

struct Drawing {
    int finer = 0;
    bool metric = false;
    bool operator==(const Drawing&) const = default;
};

// one of them as it is now, and as it is being drawn again in the background
struct Mine {
    guest_texture::Texture on;
    Drawing made, asked;
    gauge_art::Picture picture;
    std::future<gauge_art::Picture> next;
    uint32_t color = 0;
};
std::array<Mine, std::size(kOriginals)> g_mine;
uint32_t g_replaced = 0;  // the texture the game had for this draw
uint32_t g_damage = 0;    // the texture for the pieces of the bar of damage, while the game draws them

// into a quarter of the pixels, for the console's own size: letters drawn at that one would be of a few pixels each
gauge_art::Picture Smaller(const gauge_art::Picture& from) {
    gauge_art::Picture out{.side = from.side / 2};
    auto n = size_t(out.side), wide = size_t(from.side);
    out.own.resize(n * n);
    out.tint.resize(n * n);
    for (size_t y = 0; y < n; y++) {
        for (size_t x = 0; x < n; x++) {
            uint32_t sum[4]{}, alpha = 0, tint = 0;
            for (size_t i : {y * 2 * wide + x * 2, y * 2 * wide + x * 2 + 1, (y * 2 + 1) * wide + x * 2,
                             (y * 2 + 1) * wide + x * 2 + 1}) {
                uint32_t p = from.own[i], a = p >> 24;
                for (uint32_t c = 0; c < 3; c++) sum[c] += (p >> c * 8 & 255) * a;
                alpha += a;
                tint += from.tint[i] * a;
            }
            uint32_t by = std::max(alpha, 1u), to = alpha / 4 << 24;
            for (uint32_t c = 0; c < 3; c++) to |= sum[c] / by << c * 8;
            out.own[y * n + x] = to;
            out.tint[y * n + x] = uint8_t(tint / by);
        }
    }
    return out;
}

gauge_art::Picture Make(Gauge gauge, Drawing d) {
    if (d.finer > 1) return gauge_art::Draw(gauge, d.finer, d.metric);
    return Smaller(Smaller(gauge_art::Draw(gauge, 4, d.metric)));
}

// as fine as the picture shows it
int Finer(Gauge gauge) {
    uint32_t shown = (g_height * hud::g_size / 100 + 479) / 480;
    return int(std::min(std::bit_ceil(std::max(shown, 1u)), uint32_t(kFinest / gauge_art::Side(gauge))));
}

// with the player's colour, bottom row first
void Color(Mine& mine) {
    auto n = size_t(mine.picture.side);
    if (!guest_texture::Fit(mine.on, uint32_t(n), uint32_t(n))) return;
    std::vector<uint32_t> pixels(n * n);
    for (size_t y = 0; y < n; y++) {
        for (size_t x = 0; x < n; x++) {
            size_t from = (n - 1 - y) * n + x;
            uint32_t own = mine.picture.own[from], out = own & 0xFF000000;
            for (uint32_t shift = 0; shift < 24; shift += 8) {
                uint32_t part = (own >> shift & 255) + (mine.color >> shift & 255) * mine.picture.tint[from] / 255;
                out |= std::min(part, 255u) << shift;
            }
            pixels[y * n + x] = out;
        }
    }
    guest_texture::Write(mine.on, pixels);
}

// with our speedometer goes the bar that runs in its ring
bool Wanted(Gauge gauge) {
    return hud::g_sharp || (hud::g_kmh && (gauge_art::IsSpeed(gauge) || gauge == Gauge::Damage));
}

// has it drawn in the background as the settings want it now
Mine& Ask(const Original& original) {
    Mine& mine = g_mine[size_t(&original - kOriginals)];
    Drawing wanted{hud::g_sharp ? Finer(original.gauge) : 1, gauge_art::IsSpeed(original.gauge) && hud::g_kmh};
    if (mine.asked != wanted && !mine.next.valid()) {
        mine.asked = wanted;
        mine.next = std::async(std::launch::async, Make, original.gauge, wanted);
    }
    return mine;
}

// Which of them a picture is, if any. The game draws parts of the same few many times a frame, and may load another in
// the place of one: some of the pixels tell that it is still the one that was there
const Original* Which(const gpu::TextureDesc& d) {
    struct Seen {
        uint64_t some = 0;
        const Original* is = nullptr;
    };
    static std::unordered_map<uint32_t, Seen> seen;  // by address
    constexpr uint32_t kSamples = 16, kBytes = 64;
    const auto* pixels = static_cast<const uint8_t*>(HostPtr(d.data));
    const uint32_t size = gpu::LevelSize(d, 0);
    uint64_t some = size;
    for (uint32_t i = 0; i < kSamples; i++)
        some = gpu::Hash(pixels + size_t(size - kBytes) * i / (kSamples - 1), kBytes, some);
    if (seen.size() > 256) seen.clear();
    Seen& at = seen[d.data];
    if (at.some == some) return at.is;
    const uint64_t hash = gpu::Hash(pixels, size);
    const auto* found = std::ranges::find(kOriginals, hash, &Original::hash);
    at = {some, found == std::end(kOriginals) ? nullptr : found};
    return at.is;
}

// Its texture as the settings want it now, or 0 before the first is drawn. color: the player's, where
// it has any
uint32_t Current(const Original& original, std::optional<uint32_t> color = {}) {
    Mine& mine = Ask(original);
    bool changed = false;
    if (mine.next.valid() && mine.next.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        mine.picture = mine.next.get();
        mine.made = mine.asked;
        changed = true;
    }
    if (mine.picture.own.empty()) return 0;
    if (changed || (color && *color != mine.color)) {
        mine.color = color.value_or(mine.color);
        Color(mine);
    }
    return mine.on.header;
}

// the player's colour, as the palette has it
uint32_t PlayersColor(Gauge gauge, const gpu::TextureDesc& d, uint32_t palette) {
    auto [x, y] = gauge == Gauge::Map ? kMapColored : gauge_art::IsSpeed(gauge) ? kSpeedColored : kRevsColored;
    uint8_t index = G<uint8_t>(d.data + guest_texture::Place(x, d.height - 1 - y, d.width, d.height));
    return R32(palette + index * 4) & 0xFFFFFF;
}

// of a square's coordinates, which come last in each of its four corners
std::array<float, 2> MiddleOf(const std::vector<uint32_t>& vertices, size_t square, size_t each) {
    std::array<float, 2> middle{};
    for (size_t corner = 1; corner <= 4; corner++)
        for (size_t i = 0; i < 2; i++) middle[i] += std::bit_cast<float>(vertices[square + corner * each - 2 + i]) / 4;
    return middle;
}

// what of a sheet a draw shows, one square after the other, is drawn anew
bool Has(Gauge gauge, const std::vector<uint32_t>* vertices, uint32_t stride) {
    auto has = gauge == Gauge::Map ? sheet_art::HasMap : gauge == Gauge::Bars ? sheet_art::HasBars : nullptr;
    if (!has) return true;
    const size_t each = stride / 4;
    if (!vertices || each < 4 || vertices->size() < each * 4) return false;
    for (size_t square = 0; square + each * 4 <= vertices->size(); square += each * 4) {
        if (!has(MiddleOf(*vertices, square, each)[0])) return false;
    }
    return true;
}

}  // namespace

namespace gauges {

void SetHeight(uint32_t pixels) {
    // Sub-resolution passes (DLSS, reflections, effects) can share gh == 480 with the output target.
    // Hold the tallest height seen in the last second so gauges do not thrash or reallocate every frame.
    const int64_t now = NowMs();
    const uint32_t cur = g_height.load(std::memory_order_relaxed);
    if (pixels >= cur || now - g_height_seen_ms.load(std::memory_order_relaxed) > 1000) {
        g_height.store(pixels, std::memory_order_relaxed);
        g_height_seen_ms.store(now, std::memory_order_relaxed);
    }
}

void Draw(gpu::State& state, const std::vector<uint32_t>* vertices, uint32_t stride) {
    if (g_replaced || !(hud::g_sharp || hud::g_kmh) || state.vs_handle & 1 || !state.textures[0]) return;
    if (g_damage) {
        g_replaced = std::exchange(state.textures[0], g_damage);
        return;
    }
    gpu::TextureDesc d;
    if (!gpu::Describe(state.textures[0], d) || d.format != kPalette8 || d.width != d.height ||
        (d.width != gauge_art::kSide && d.width != gauge_art::kSheetSide) || !state.palettes[0])
        return;
    const Original* found = Which(d);
    if (!found || !Wanted(found->gauge) || !Has(found->gauge, vertices, stride)) return;
    uint32_t palette = mem::VirtualFromPhysical(R32(state.palettes[0] + 4));
    // what cuts the map round is of a copy of the picture whose palette is left as it came
    const bool colored = found->gauge != Gauge::Map || !sheet_art::IsHole(MiddleOf(*vertices, 0, stride / 4)[1]);
    const auto color = colored ? std::optional(PlayersColor(found->gauge, d, palette)) : std::nullopt;
    if (uint32_t mine = Current(*found, color)) g_replaced = std::exchange(state.textures[0], mine);
}

void Drawn(gpu::State& state) {
    if (g_replaced) state.textures[0] = std::exchange(g_replaced, 0);
}

}  // namespace gauges

// The speedometer is set up as a race loads: its pictures are ready when it first shows
X86_EXTERN_FUNC(__imp__sub_000DA300);
X86_FUNC(sub_000DA300) {
    for (const Original& original : kOriginals)
        if (Wanted(original.gauge)) Ask(original);
    __imp__sub_000DA300(ctx, base);
}

// The bar of damage around it: thiscall(). Its pieces are laid out in whole pixels by hudDamageShared (tune/hud/dynamic)
X86_EXTERN_FUNC(__imp__sub_000D5BF0);
X86_FUNC(sub_000D5BF0) {
    constexpr uint32_t kShared = 0x50757C;  // pointer to it
    struct Layout {
        int32_t wide, high, left, top, middle_x, middle_y;
        bool operator==(const Layout&) const = default;
    };
    constexpr uint32_t kLayout = 0x30;
    constexpr Layout kConsole{23, 5, 1, 7, -46, 19};  // of one player alone; split screens and mods have others
    Layout* const layout = R32(kShared) ? &G<Layout>(R32(kShared) + kLayout) : nullptr;
    if (Wanted(Gauge::Damage) && layout && *layout == kConsole)
        g_damage = Current(*std::ranges::find(kOriginals, Gauge::Damage, &Original::gauge));
    if (!g_damage) return __imp__sub_000D5BF0(ctx, base);
    constexpr sheet_art::DamagePiece kPiece;
    *layout = {kPiece.wide, kPiece.high, kPiece.left, kPiece.top, kPiece.middle_x, kPiece.middle_y};
    __imp__sub_000D5BF0(ctx, base);
    *layout = kConsole;
    g_damage = 0;
}

// The speedometer: thiscall(). Its scale in kilometres ends a little before the one in miles
X86_EXTERN_FUNC(__imp__sub_000DA500);
X86_FUNC(sub_000DA500) {
    constexpr uint32_t kPerEnd = 0x3C;  // of the needle's way for a mile an hour, float
    constexpr float kKilometres = 1.609344f;
    float& part = G<float>(ctx.ecx + kPerEnd);
    float before = part;
    if (hud::g_kmh) part *= kKilometres / gauge_art::kMetricEnds;
    __imp__sub_000DA500(ctx, base);
    part = before;
}
