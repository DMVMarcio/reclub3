// A piece that lies is painted on the ground the picture has at its place, whatever its height and slope, as the
// pavements the game keeps know nothing of kerbs. One that flies is a small sheet of its own.
#include "game/litter_pass.h"

#include <algorithm>
#include <cstring>

#include "common/effects.h"
#include "game/air.h"
#include "game/light_hlsl.h"
#include "game/litter.h"
#include "game/menus.h"
#include "game/steam.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

struct Sent {
    float place[3], half;  // as the camera sees it
    float along[3], kind;  // and one more for each that lies
    float across[3], own;
};
constexpr float kLies = 8, kCover = 3;  // the kind of a manhole's cover, after those of litter
constexpr float kCoverHalf = 0.37f;     // metres
constexpr size_t kFloats = sizeof(Sent) / sizeof(float), kAirFloats = sizeof(air::Air) / sizeof(float);
constexpr size_t kMost = 300;  // in one pass
constexpr float kNear = -0.3f;
static_assert(sizeof(air::Air) + kMost * sizeof(Sent) <= gpu::kPassBytes);

const char* const kHlsl = AIR_HLSL("float4 pieces[900];") R"(
struct Out {
    float4 at : SV_Position;
    float2 part : PART;    // of a flying piece, -1 to 1
    float3 where : WHERE;  // and its place
    nointerpolation uint which : WHICH;
    nointerpolation float3 light : LIGHT;
};

static const float3 SKY = float3(0.62, 0.64, 0.72);  // of the lit city
static const float LAMPS = 2.2;
static const float BAND = 0.35;  // metres above and below its place in which there is its ground

Out place_piece(uint id : SV_VertexID) {
    Out o = (Out)0;
    uint which = id / 6, n = id % 6;
    float2 corner = float2(n == 1 || n == 2 || n == 4 ? 1 : -1, n == 2 || n == 4 || n == 5 ? 1 : -1);
    float4 a = pieces[which * 3], b = pieces[which * 3 + 1], c = pieces[which * 3 + 2];
    o.which = which;
    o.part = corner;
    bool lies = b.w >= 8;
    // on the ground: all pixels it may be in, whatever the height of the ground there
    float reach = a.w * 1.45;
    float3 at = lies ? a.xyz + float3(corner.x * reach, 0, 0) + up * corner.y * (reach + BAND)
                     : a.xyz + (b.xyz * corner.x + c.xyz * corner.y) * a.w * 1.1;
    o.where = at;
    if (at.z > -0.3) {
        o.at = float4(2, 2, 0, 1);
        return o;
    }
    o.at = Corner(Pixel(at));
    float3 faces = lies ? up : normalize(cross(b.xyz, c.xyz));
    float3 sum = SKY;
    for (uint i = 0; i < uint(lights); i++) {
        Light l = Sent(i);
        float3 to = l.lamp - a.xyz;
        float away = length(to);
        to /= max(away, 1e-3);
        // paper and leaves let some through
        float facing = lies ? saturate(dot(faces, to)) : 0.35 + 0.65 * abs(dot(faces, to));
        sum += l.colour * InAir(l, to, max(away, 0.7)) * facing * LAMPS;
    }
    o.light = sum;
    return o;
}

float Hash(float n) { return frac(sin(n * 127.1) * 43758.5453); }

// colour, and in alpha how much of the pixel it covers; p: -1 to 1, soft: a pixel's size in that
float4 Shape(uint kind, float own, float2 p, float soft) {
    float3 colour;
    float edge;
    if (kind == 3) {  // iron, with a rim and rows of holes
        float far = length(p), rim = smoothstep(0.80, 0.84, far) * smoothstep(0.94, 0.90, far);
        float2 cell = abs(frac(p * 4 + 0.5) - 0.5);
        float hole = smoothstep(0.30, 0.22, max(cell.x, cell.y * 1.6)) * step(far, 0.72) * saturate(1.3 - soft * 5);
        colour = float3(0.13, 0.13, 0.14) * (1 - 0.85 * hole) * (1 - 0.6 * rim);
        return float4(colour, saturate((0.97 - far) / max(soft, 0.02) + 0.5));
    }
    if (kind == 0) {  // a leaf: pointed at both ends, its rib and the dark between its veins
        float wide = (1 - p.x * p.x) * (0.42 + 0.2 * Hash(own)) + 0.05 * sin(p.x * 13 + own);
        edge = wide - abs(p.y);
        float pick = Hash(own + 3);
        colour = pick < 0.35 ? float3(0.36, 0.23, 0.11) : pick < 0.6 ? float3(0.42, 0.34, 0.15)
               : pick < 0.8 ? float3(0.27, 0.29, 0.10) : float3(0.28, 0.14, 0.09);
        colour *= 0.8 + 0.25 * smoothstep(0.02, 0.10 + soft, abs(p.y)) - 0.12 * sin(abs(p.y) * 16 - p.x * 9);
        edge *= 0.8;
    } else {
        float tall = kind == 1 ? 0.72 : 0.5 + 0.4 * Hash(own + 1);
        // torn and folded edges
        float torn = (kind == 1 ? 0.05 : 0.16) * (sin(p.x * 7 + own) + sin(p.y * 9 + own * 2) * 0.6);
        edge = min(1 - abs(p.x), tall - abs(p.y)) + torn - (kind == 1 ? 0.06 : 0.16);
        float pick = Hash(own + 5);
        colour = pick < 0.55 ? float3(0.62, 0.60, 0.55) : pick < 0.75 ? float3(0.45, 0.36, 0.24)
               : pick < 0.89 ? float3(0.55, 0.53, 0.50) : pick < 0.94 ? float3(0.40, 0.14, 0.12) : pick < 0.97 ? float3(0.16, 0.24, 0.36) : float3(0.55, 0.45, 0.14);
        if (kind == 1) {
            // print, and folds that shade it
            float lines = step(0.45, frac(p.y * 11)) * step(abs(p.x), 0.8) * step(abs(p.y), 0.6) * step(0.06, abs(p.x));
            colour *= 1 - 0.3 * lines * saturate(1 - soft * 6);
            colour *= 0.88 + 0.16 * sin(p.x * 3 + own) * sin(p.y * 4 + own * 1.7);
        }
    }
    return float4(colour, saturate(edge / max(soft, 0.02) + 0.5));
}

float4 piece(Out i) : SV_Target {
    float4 a = pieces[i.which * 3], b = pieces[i.which * 3 + 1], c = pieces[i.which * 3 + 2];
    bool lies = b.w >= 8;
    uint kind = uint(lies ? b.w - 8 : b.w);
    float2 p = i.part * 1.1;
    float away = -a.z, soft = away * wide / scale.x / a.w;
    float shown = smoothstep(48, 32, length(a.xyz));
    if (lies) {
        float3 here = Place(i.at.xy), to = here - a.xyz;
        if (abs(dot(to, up)) > BAND) return 0;
        // walls and wheels are not ground
        float3 faces = Normal(i.at.xy, here);
        if (dot(faces, up) < 0.75) return 0;
        p = float2(dot(to, b.xyz), dot(to, c.xyz)) / a.w;
        soft *= lerp(1, 1 / max(dot(faces, normalize(-here)), 0.1), 0.5);
    } else {
        if (-i.where.z > Ahead(i.at.xy) + 0.03) return 0;
    }
    float4 drawn = Shape(kind, c.w, p, soft);
    drawn.a *= shown;
    float3 light = i.light * drawn.rgb;
    light /= 1 + max(light.r, max(light.g, light.b)) * 0.4;
    return float4(light * drawn.a, drawn.a);
}
)";

}  // namespace

namespace litter_pass {

bool Wanted() { return (effects::g_litter && !menus::InFrontEnd()) || steam::Wanted(); }

void Send(const Camera& camera, const std::vector<light_sources::Light>& lights) {
    std::vector<Sent> all;
    auto seen = [&](const Vec3& v, float out[3]) {
        out[0] = Dot(v, camera.right);
        out[1] = Dot(v, camera.up);
        out[2] = Dot(v, camera.back);
    };
    auto add = [&](Sent s, const Vec3& place, const Vec3& along, const Vec3& across) {
        seen(place - camera.place, s.place);
        // a metre more, for the ground may be higher or lower
        if (s.place[2] > kNear || std::abs(s.place[0]) > -s.place[2] * camera.wide + 1 ||
            std::abs(s.place[1]) > -s.place[2] * camera.high + 1)
            return;
        seen(along, s.along);
        seen(across, s.across);
        all.push_back(s);
    };
    if (effects::g_litter) {
        for (const litter::Piece& piece : litter::Step(camera.place))
            add({.half = piece.half, .kind = float(piece.kind) + (piece.lies ? kLies : 0), .own = float(piece.own)},
                piece.place, piece.along, piece.across);
    }
    if (steam::Wanted()) {
        for (const Vec3& cover : steam::Covers())
            add({.half = kCoverHalf, .kind = kCover + kLies}, cover, {1, 0, 0}, {0, 0, 1});
    }
    if (all.empty()) return;
    std::ranges::sort(all, {}, [](const Sent& s) { return s.place[2]; });  // the farthest first
    const air::Air air = air::Of(camera, lights);
    std::vector<float> values(kAirFloats + all.size() * kFloats);
    std::memcpy(values.data(), &air, sizeof(air));
    std::memcpy(values.data() + kAirFloats, all.data(), all.size() * sizeof(Sent));
    d3d::Post(scene::kLitter, values.data(), uint32_t(values.size()));
}

void Draw(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    if (count <= kAirFloats) return;
    air::Air air;
    std::memcpy(&air, values, sizeof(air));
    gpu::TargetBase* picture = nullptr;
    gpu::PassInfo pass{.hlsl = kHlsl, .vs = "place_piece", .ps = "piece", .blend = gpu::PassBlend::Over};
    pass.in[0] = air::Fit(context, state, air, picture, pass.rect);
    if (!pass.in[0]) return;
    const size_t all = (count - kAirFloats) / kFloats;
    std::vector<uint8_t> bytes(gpu::kPassBytes);
    std::memcpy(bytes.data(), &air, sizeof(air));
    pass.constants = bytes.data();
    for (size_t i = 0; i < all; i += kMost) {
        const size_t some = std::min(all - i, kMost);
        std::memcpy(bytes.data() + sizeof(air), values + kAirFloats + i * kFloats, some * sizeof(Sent));
        pass.bytes = sizeof(air) + some * sizeof(Sent);
        pass.vertices = uint32_t(some * 6);
        context.RunPass(pass, *picture);
    }
}

}  // namespace litter_pass
