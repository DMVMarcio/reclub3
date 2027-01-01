// The console's walls and grounds are flat, with a picture on them. What is darker in it than the most of it is mostly a
// joint, a crack, the inside of a window: here that lies deeper, and each look is followed down until it meets something
// (parallax occlusion mapping). How deep goes by how wide such places are: a joint between stones is not a window.
//
// Each picture is looked through once for that, as it is first drawn. The shape of the city stays as it is: the outline
// of a wall is straight, and wheels roll over all of it.
#include "game/real_depth.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

#include "common/effects.h"
#include "game/sun_moon.h"
#include "game/texture_pixels.h"
#include "game/water.h"
#include "game/window_rooms.h"
#include "game/worn_road.h"
#include "gpu/shaders.h"
#include "gpu/texture.h"
#include "kernel/kernel.h"

namespace {

constexpr size_t kMark = 5;       // the first of three registers of the vertex programs, which these draws have none of
constexpr size_t kView = 2;       // D3DTS_VIEW
constexpr float kMarked = -4099;  // window_rooms.cpp, worn_road.cpp and live_signs.cpp have those before it

const char* const kHlsl = R"(
// of the picture: how bright most of it is, how much darker the deepest is (less than 0 where that is brighter), how many
// texels wide such places are; how strong it is asked for; which way is up and where the sun's or the moon's light is
#define DEEP_BASE c[5].y
#define DEEP_RANGE c[5].z
#define DEEP_WIDE c[5].w

float Low(float2 uv) {
    float4 seen = tex0.SampleLevel(smp0, uv, 0);
    float low = saturate((DEEP_BASE - dot(seen.rgb, float3(0.299, 0.587, 0.114))) / DEEP_RANGE);
    return seen.a < 0.5 ? 1 : low * low * (3 - 2 * low);
}

// where a look at `uv` ends, and how much light comes there
float2 Into(float2 uv, float3 seen, out float light) {
    light = 1;
    float2 du = ddx(uv), dv = ddy(uv);
    float3 right = ddx(seen), down = ddy(seen), faces = cross(right, down);
    float away = length(seen), area = max(dot(faces, faces), 1e-20);
    float3 ray = seen / away, normal = faces / sqrt(area);
    if (dot(normal, ray) > 0) normal = -normal;
    // the picture's coordinates to the metre, along the surface
    float3 by_right = cross(down, faces) / area, by_down = cross(faces, right) / area;
    float3 u = by_right * du.x + by_down * dv.x, v = by_right * du.y + by_down * dv.y;
    float texel = 1 / max(sqrt(length(u) * texsize[0].x * length(v) * texsize[0].y), 1e-3);  // metres
    bool ground = abs(dot(normal, c[6].xyz)) > 0.7;
    float deep = min(0.9 * DEEP_WIDE * texel, ground ? 0.07 : 0.24) * c[6].w * saturate((70 - away) / 30);

    // so much along the surface for all of the depth; not without an end where it is only grazed
    float down_to = max(-dot(ray, normal), 0.12);
    float3 slides = (ray + normal * -dot(ray, normal)) / down_to * deep;
    float2 way = float2(dot(u, slides), dot(v, slides));
    float pixel = max(length(right), length(down)) * down_to;  // about what one covers across the look
    if (deep < 0.35 * pixel || deep < 0.001) return uv;

    float before = Low(uv), at = 0, last = 0;
    if (before > 0) {
        int steps = int(clamp(length(way * texsize[0].xy) * 2, 4, 32));
        float here = before;
        [loop] for (int i = 1; i <= steps && here > at; i++) {
            last = at;
            before = here;
            at = float(i) / steps;
            here = Low(uv + way * at);
        }
        // between the last two the look crosses the surface
        if (here > at) {
            at = 1;
        } else {
            [unroll] for (int j = 0; j < 3; j++) {
                float over = before - last, under = at - here, middle = lerp(last, at, over / max(over + under, 1e-4));
                float there = Low(uv + way * middle);
                if (there > middle) {
                    last = middle;
                    before = there;
                } else {
                    at = middle;
                    here = there;
                }
            }
        }
    }
    float2 found = uv + way * at;

    // what stands towards the light over the place it found
    float3 sun = c[7].xyz;
    float3 lit = ground ? sun : c[6].xyz;
    lit -= normal * dot(lit, normal);
    lit = lit / max(length(lit), 1e-3) * 1.1;
    float2 climbs = float2(dot(u, lit), dot(v, lit)) * deep;
    float dark = 0;
    [unroll] for (int k = 1; k <= 3; k++) {
        float up = at * k / 3.5;
        dark = max(dark, (at - up) - Low(found + climbs * up));
    }
    light = 1 - 0.65 * saturate(dark * 1.6);
    return found;
}
)";

// what a picture tells of itself
struct Surface {
    float base = 0, range = 0, wide = 0;  // as the shader has them; flat for a range of 0
};

uint8_t Bright(const uint8_t* bgra) { return uint8_t((77 * bgra[2] + 150 * bgra[1] + 29 * bgra[0]) >> 8); }

// how long in the middle the unbroken rows of such texels are
float Run(const std::vector<bool>& such, size_t w, size_t h, bool down) {
    size_t runs = 0, texels = 0;
    const size_t lines = down ? w : h, length = down ? h : w;
    for (size_t line = 0; line < lines; line++) {
        bool before = false;
        for (size_t i = 0; i < length; i++) {
            const bool is = down ? such[i * w + line] : such[line * w + i];
            runs += is && !before;
            texels += is;
            before = is;
        }
    }
    return runs ? float(texels) / float(runs) : 0;
}

Surface Look(const gpu::TextureDesc& d, const void* pixels, uint32_t size, bool windows) {
    constexpr uint32_t kDxt1 = 0xC, kDxt3 = 0xE, kDxt5 = 0xF;  // D3DFMT
    constexpr float kHoles = 0.04f;                            // more than that in it are leaves or bars
    if (d.width < 32 || d.height < 32 || d.depth > 1) return {};
    gpu::texturedumper::Image image{.width = d.width, .height = d.height};
    image.format = d.format == kDxt1   ? DXGI_FORMAT_BC1_UNORM
                   : d.format == kDxt3 ? DXGI_FORMAT_BC2_UNORM
                   : d.format == kDxt5 ? DXGI_FORMAT_BC3_UNORM
                                       : DXGI_FORMAT_UNKNOWN;
    const uint32_t pitch = d.width / 4 * (d.format == kDxt1 ? 8 : 16);
    if (image.format == DXGI_FORMAT_UNKNOWN || size < pitch * (d.height / 4)) return {};
    image.levels.resize(1);
    image.levels[0].pitch = pitch;
    const auto* from = static_cast<const uint8_t*>(pixels);
    image.levels[0].px.assign(from, from + size);
    if (!texture_pixels::UnpackBgra(image)) return {};

    const size_t w = d.width, h = d.height, count = w * h;
    std::vector<uint8_t> bright(count);
    std::array<size_t, 256> many{};
    size_t holes = 0, colourful = 0;
    for (size_t i = 0; i < count; i++) {
        const uint8_t* p = &image.levels[0].px[i * 4];
        const auto [low, high] = std::minmax({p[0], p[1], p[2]});
        colourful += size_t(high - low);
        if (p[3] < 128) {
            holes++;
        } else {
            many[bright[i] = Bright(p)]++;
        }
    }
    if (holes > count / 8 * 7 || (!windows && float(holes) > kHoles * float(count))) return {};
    const auto at = [&](float share) {  // of the texels are darker than that
        size_t left = size_t(share * float(count - holes)), i = 0;
        for (; i < 255 && left >= many[i]; i++) left -= many[i];
        return float(i);
    };
    const float middle = at(0.6f), dark = at(0.03f), light = at(0.97f);
    if (middle < 10) return {};
    const float deepest = holes ? 0 : dark, falls = (middle - deepest) / middle, rises = (light - middle) / middle;

    std::vector<bool> such(count);
    const auto mark = [&](bool lighter, float limit) {
        size_t marked = 0;
        for (size_t i = 0; i < count; i++)
            marked += such[i] = lighter ? float(bright[i]) > limit : float(bright[i]) < limit;
        return std::pair{std::min(Run(such, w, h, false), Run(such, w, h, true)), float(marked) / float(count)};
    };
    if (!windows) {
        // a sign, a poster, goods in a shop: bright things on dark ones, or strong colours
        if (rises > 0.8f || float(colourful) > 0.2f * 255 * float(count)) return {};
        // joints are darker than stones, but for those of tiles, which are thin and light
        if (falls < 0.3f && rises > 0.2f) {
            const auto [thin, lights] = mark(true, (middle + light) / 2);
            if (thin < 3 && lights > 0.04f && lights < 0.3f) return {(middle + 8) / 255, (middle - light) / 255, thin};
        }
    }
    // smooth concrete and plaster have nothing in them
    if (falls < 0.2f) return {};
    const auto [wide, share] = mark(false, (middle + deepest) / 2);
    if (share < 0.004f) return {};
    if (!windows) {
        // neither one nor the other: most of a picture that is so shows things, or a light that fades along the wall
        size_t between = 0;
        for (size_t i = size_t(deepest + 0.2f * (middle - deepest)); float(i) < deepest + 0.7f * (middle - deepest);
             i++)
            between += many[i];
        const float vague = float(between) / float(count);
        if ((vague > 0.3f && falls > 0.7f) || (vague > 0.1f && wide >= 9)) return {};
    }
    const float shows = std::clamp((falls - 0.2f) / 0.2f, 0.0f, 1.0f);
    const float start = middle - 0.25f * (middle - deepest);
    return {start / 255, std::max(start - deepest, 8.0f) / 255, wide * shows};
}

// on the game's thread. The game loads others in the place of those left behind
std::map<std::pair<uint32_t, uint64_t>, Surface> g_found;  // by address and the first pixels

const Surface* Find(const gpu::State& state, bool windows) {
    gpu::TextureDesc d;
    if (!gpu::DescribeStage(state, 0, d) || d.cube) return nullptr;
    const void* pixels = kernel::HostPtr(d.data);
    const uint32_t size = gpu::LevelSize(d, 0);
    const std::pair place{d.data, gpu::Hash(pixels, std::min(size, 256u), windows)};
    if (auto at = g_found.find(place); at != g_found.end()) return &at->second;
    // a picture takes up to a millisecond: a quarter of the time at most, when a new part of the city comes into view
    static std::chrono::steady_clock::time_point next;
    const auto begins = std::chrono::steady_clock::now();
    if (begins < next) return nullptr;
    if (g_found.size() > 4096) g_found.clear();
    const Surface& found = g_found[place] = Look(d, pixels, size, windows);
    const auto ends = std::chrono::steady_clock::now();
    next = ends + 3 * (ends - begins);
    return &found;
}

// the city is drawn without vertex programs, and its solid parts with nothing in the last two textures
bool CanBe(const gpu::State& s) {
    return s.textures[0] && !s.textures[2] && !s.textures[3] && !(s.vs && !s.vs->program.empty()) &&
           s.rs[gpu::kRsZEnable] && s.simple[gpu::kMZWriteEnable / 4] != 0;
}

bool g_changed = false;
std::array<std::array<float, 4>, 3> g_kept;

bool Put(std::string& in, std::string_view what, std::string_view by) {
    const size_t at = in.find(what);
    if (at == std::string::npos) return false;
    in.replace(at, what.size(), by);
    return true;
}

}  // namespace

namespace real_depth {

void BeforeDraw(gpu::State& state) {
    g_changed = false;
    if (Strength() <= 0 || !CanBe(state) || worn_road::Variant(state) || water::Variant(state)) return;
    const Surface* surface = Find(state, window_rooms::Variant(state) != 0);
    if (!surface || surface->range == 0) return;
    g_changed = true;
    std::copy_n(state.vsc.begin() + kMark, g_kept.size(), g_kept.begin());
    state.vsc[kMark] = {kMarked, surface->base, surface->range, surface->wide};
    // as the camera sees them
    const std::array<float, 16>& view = state.transforms[kView];
    const scene::Vec3 way = sun_moon::Now().lights;
    state.vsc[kMark + 1] = {view[4], view[5], view[6], Strength()};
    for (size_t i = 0; i < 3; i++)
        state.vsc[kMark + 2][i] = way[0] * view[i] + way[1] * view[4 + i] + way[2] * view[8 + i];
}

void AfterDraw(gpu::State& state) {
    if (g_changed) std::ranges::copy(g_kept, state.vsc.begin() + kMark);
    g_changed = false;
}

float Strength() { return effects::g_real_depth ? float(effects::g_real_depth_percent) / 100 : 0; }

uint32_t Variant(const gpu::State& state) { return state.vsc[kMark][0] == kMarked && CanBe(state) ? kVariant : 0; }

std::string Vertex(std::string hlsl) {
    Put(hlsl, "    o.tc2 = oT2;\n", "    o.tc2 = float4(vp, 1);\n");
    return hlsl;
}

std::string Pixel(std::string hlsl) {
    const std::string_view first = "float4 t0 = tex0.Sample(smp0, ", last = ");\n";
    const size_t at = hlsl.find(first), end = at == std::string::npos ? at : hlsl.find(last, at);
    if (end == std::string::npos) return hlsl;
    const std::string uv = hlsl.substr(at + first.size(), end - at - first.size());
    hlsl.replace(at, end + last.size() - at,
                 "float deep_light;\nfloat2 deep_uv = Into(" + uv + ", i.tc2.xyz, deep_light);\n" +
                     "float4 t0 = tex0.SampleGrad(smp0, deep_uv, ddx(" + uv + "), ddy(" + uv +
                     "));\nt0.rgb *= deep_light;\n");
    Put(hlsl, "float4 main(", std::string(kHlsl) + "float4 main(");
    return hlsl;
}

}  // namespace real_depth
