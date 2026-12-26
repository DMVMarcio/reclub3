// The console draws a wall with its windows left out, and in the same draw a picture of a room or a shop that shows
// through them, flat on the glass. Here the same picture stands some way behind it, over its own floor: as one drives by,
// frames, bars and posters pass before what is inside. The glass shows the street the more it is grazed.
#include "game/window_rooms.h"

#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <string_view>
#include <utility>

#include "common/effects.h"
#include "gpu/shaders.h"
#include "gpu/texture.h"
#include "kernel/kernel.h"
#include "xdk/d3d8.h"

namespace {

constexpr size_t kMark = 0;       // the first of four registers of the vertex programs, which these draws have none of
constexpr size_t kView = 2;       // D3DTS_VIEW
constexpr float kMarked = -4096;  // car_paint.cpp marks it above zero

const char* const kHlsl = R"(
static const float FRONT = 9;  // metres, a house across the street

float Random(float2 cell) { return frac(sin(dot(cell, float2(12.9898, 78.233))) * 43758.5453); }

// what the glass shows of the street, and how much of it: little seen straight, most of it grazed
float4 Street(float3 at, float3 normal, float3 ray) {
    float slant = 1 - abs(dot(normal, ray));
    float3 back = reflect(ray, normal), from = at - float3(c[1].w, c[2].w, c[3].w);
    float3 way = float3(dot(c[1].xyz, back), dot(c[2].xyz, back), dot(c[3].xyz, back));
    float3 place = float3(dot(c[1].xyz, from), dot(c[2].xyz, from), dot(c[3].xyz, from));
    // houses some lit and some dark stand at the same places as one drives by
    float2 front = (place.xz + way.xz * (15 / max(length(way.xz), 0.2))) / FRONT;
    float2 by = fwidth(front), cell = floor(front), t = smoothstep(0, 1, front - cell);
    float lit = lerp(lerp(Random(cell), Random(cell + float2(1, 0)), t.x),
                     lerp(Random(cell + float2(0, 1)), Random(cell + 1), t.x), t.y);
    lit = lerp(1, 0.2 + 1.6 * lit, saturate(1.5 - 2 * max(by.x, by.y)));
    float low = (way.y - 0.08) / (way.y > 0.08 ? 0.18 : 0.07);
    float shows = 2 * exp(-low * low) * lit + saturate(way.y * 4);
    slant *= slant;
    return float4(fogcolor.rgb * shows, 0.05 + 0.75 * slant * slant);
}

// `at` as the camera sees it
float4 Room(float3 at, float2 uv) {
    float2 across = ddx(uv), along = ddy(uv);
    float3 right = ddx(at), down = ddy(at), faces = cross(right, down);
    float area = max(dot(faces, faces), 1e-20);
    float3 ray = normalize(at), normal = faces / sqrt(area);

    // how the picture lies on the wall: its rooms to the metre, each way
    float2 rooms = c[0].yz;
    float3 by_right = cross(down, faces) / area, by_down = cross(faces, right) / area;
    float3 u = (by_right * across.x + by_down * along.x) * rooms.x, v = (by_right * across.y + by_down * along.y) * rooms.y;
    float wide = length(u), high = length(v);
    bool whole = wide > 0.1 && high > 0.1 && wide < 4 && high < 4;

    // the picture stands back from the glass, and goes on past its sides, over one floor. Small ones are left where
    // they were, for nothing to be told apart there
    float2 pixel = max(abs(across), abs(along)) * rooms;
    float deep = whole ? min(1.1 / max(wide, high), c[0].w) * saturate(1.6 - 26 * max(pixel.x, pixel.y)) : 0;
    float far = deep / max(abs(dot(ray, normal)), 0.25);
    float2 in_rooms = uv * rooms, hit = in_rooms + float2(dot(u, ray), dot(v, ray)) * far;
    // the floor and the ceiling show the picture's own ends, turned over
    float story = floor(in_rooms.y), end = 1.5 * rooms.y / texsize[1].y, up = hit.y - story;
    float turned = clamp(1 - abs(2 * frac(up * 0.5) - 1), end, 1 - end);
    float2 inside = float2(hit.x, deep > 0 ? story + turned : hit.y);
    float4 seen = tex1.SampleGrad(smp1, inside / rooms, across, along);
    // darker as they come near, not at once, or surface relief would draw a line where they start
    seen.rgb *= 1 - 0.4 * saturate((abs(up - 0.5) - 0.5) * 5) * saturate(2 * deep - 0.5);

    float4 street = Street(at, normal, ray);
    return float4(lerp(seen.rgb * tfactor.rgb, street.rgb, street.a), seen.a);
}
)";

// How a picture is laid out: the rooms side by side and one over the other in it, and how far behind the glass they are
// at most, in metres. Those that are not here show one shop
struct Shape {
    float across, over, deepest;
};
constexpr Shape kShop = {1, 1, 1.8f}, kCeilings = {1, 4, 1.8f};
// what is right behind the glass: curtains and blinds, posters, doors
constexpr Shape kWindows = {8, 8, 0.25f}, kClose = {1, 1, 0.2f};

struct Known {
    uint64_t key;  // as texturedumper::Key
    Shape shape;
};
constexpr Known kKnown[] = {
    {0x8898ccb86a221cde, kWindows},  {0x4f69372080af7771, kWindows}, {0x348211e27f60ecb4, kWindows},
    {0xe6662d00b786a650, kWindows},  {0xb273afc5331633eb, kWindows}, {0xe131b9fb87ee4c3c, kWindows},
    {0xe432687460fca21f, kWindows},  {0xed4bfad1a6f44e3f, kWindows}, {0xb07aa959dbb4cc7b, kCeilings},
    {0xdf78b5ad41e1b891, kCeilings}, {0x626f678cb3945e82, kClose},   {0x4885c09cc94b6b3f, kClose},
    {0x4e63422fb1fc670b, kClose},    {0xc779799a0f8d3192, kClose},   {0x91badf76e5444dfa, kClose},
    {0xfa30c1be18536eda, kClose},    {0xa783e7752d1f26b7, kClose},   {0xb214bb3ba44c6fb8, kClose},
    {0x26c048eebccb55e0, kClose},    {0x1115b042deb850b4, kClose},   {0x6d681eee9be4a641, kClose},
    {0x78982ab1c13442e9, kClose},    {0x8aa9bc1060e08d50, kClose},   {0x176bd7cc4ffff44a, kClose},
    {0xdf964207c7cae64a, kClose},    {0x730baba22de35da0, kClose},   {0xd8ea8e536dfc4ff9, kClose},
    {0xe6adaabb75bbff95, kClose},    {0xe476237ab90fd3c7, kClose},   {0xcd6110dc9dc68714, kClose},
    {0xc6de9eed0fc005d4, kClose},    {0x3c232c87de9f93e3, kClose},
};

// on the game's thread. The game loads others in the place of those left behind
std::map<std::pair<uint32_t, uint64_t>, Shape> g_shapes;  // by address and the first pixels

Shape Find(const gpu::State& state) {
    gpu::TextureDesc d;
    if (!gpu::DescribeStage(state, 1, d)) return kShop;
    const void* pixels = kernel::HostPtr(d.data);
    uint32_t size = gpu::LevelSize(d, 0);
    std::pair place{d.data, gpu::Hash(pixels, std::min(size, 256u))};
    if (auto at = g_shapes.find(place); at != g_shapes.end()) return at->second;
    uint32_t shape[] = {d.format, d.width, d.height};
    uint64_t key = gpu::Hash(pixels, size, gpu::Hash(shape, sizeof(shape)));
    const Known* known = std::ranges::find(kKnown, key, &Known::key);
    if (g_shapes.size() > 4096) g_shapes.clear();
    return g_shapes[place] = known != std::end(kKnown) ? known->shape : kShop;
}

bool g_changed = false;
std::array<std::array<float, 4>, 4> g_kept;

// the wall, then the room by a colour of the block, then the second added where the wall has a hole
bool IsWindows(const gpu::State& s) {
    using namespace gpu;
    if (!s.textures[0] || !s.textures[1] || s.textures[2] || s.ps || (s.vs && !s.vs->program.empty())) return false;
    constexpr uint32_t kModulate = 4, kModulateAlphaAdd = 18, kFactor = 3;  // D3DTOP, D3DTA
    return s.tss[1][kTssColorOp] == kModulate && s.tss[1][kTssColorArg2] == kFactor &&
           s.tss[2][kTssColorOp] == kModulateAlphaAdd;
}

bool Put(std::string& in, std::string_view what, std::string_view by) {
    size_t at = in.find(what);
    if (at == std::string::npos) return false;
    in.replace(at, what.size(), by);
    return true;
}

}  // namespace

namespace window_rooms {

void BeforeDraw(gpu::State& state) {
    g_changed = effects::g_window_rooms && IsWindows(state);
    if (!g_changed) return;
    std::copy_n(state.vsc.begin() + kMark, g_kept.size(), g_kept.begin());
    Shape shape = Find(state);
    state.vsc[kMark] = {kMarked, shape.across, shape.over, shape.deepest};
    // the axes of the world and its middle, as the camera sees them
    const std::array<float, 16>& view = state.transforms[kView];
    for (size_t i = 0; i < 3; i++)
        state.vsc[kMark + 1 + i] = {view[i * 4], view[i * 4 + 1], view[i * 4 + 2], view[12 + i]};
}

void AfterDraw(gpu::State& state) {
    if (g_changed) std::ranges::copy(g_kept, state.vsc.begin() + kMark);
    g_changed = false;
}

uint32_t Variant(const gpu::State& state) { return state.vsc[kMark][0] == kMarked && IsWindows(state) ? kVariant : 0; }

std::string Vertex(std::string hlsl) {
    Put(hlsl, "    o.tc2 = oT2;\n", "    o.tc2 = float4(vp, 1);\n");
    return hlsl;
}

std::string Pixel(std::string hlsl) {
    std::string kept = hlsl;
    size_t at = hlsl.find("float4 t1 = tex1.Sample(");
    if (at == std::string::npos) return hlsl;
    size_t end = hlsl.find('\n', at);
    hlsl.replace(at, end - at, "float4 t1 = Room(i.tc2.xyz, tc1.xy + texsize[1].zw);");
    // Room has the block's colour in it already, which the street in the glass does not take
    if (!Put(hlsl, "saturate((t1).rgb * (tfactor).rgb)", "saturate((t1).rgb)")) return kept;
    return Put(hlsl, "float4 main(", std::string(kHlsl) + "float4 main(") ? hlsl : kept;
}

}  // namespace window_rooms
