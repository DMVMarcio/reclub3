// A picture of the street as the light sees it: what stands nearest to it over each place. A place farther from the light
// than its picture says lies in the shadow.
//
// The shapes are the game's own, read as it draws them: cars in each frame, for they move; trees, lamp posts, signs and
// railings once, by ray_blocks.cpp, which has those out of sight drawn too. They are kept in one large picture of corners,
// whose last rows hold the people of this frame alone, for each step gives them another shape. All are drawn together by
// a vertex shader that finds its thing in a list. The renderer's passes have no depth: the
// larger of two heights stays by the way they blend.
#include "game/sun_casters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/effects.h"
#include "common/ray_tracing.h"
#include "game/picture_holes.h"
#include "game/mod_objects.h"
#include "game/ray_blocks.h"
#include "game/ray_mesh.h"
#include "game/sky_light.h"
#include "game/view.h"
#include "gpu/shaders.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

constexpr uint32_t kSide = 2048;                // texels of the shadow's picture
constexpr float kHalf = 72, kAhead = 46;        // metres: half of what it covers, and how far ahead of the camera
constexpr float kNothing = -10000;              // where nothing is
constexpr uint32_t kWide = 2048, kHigh = 2048;  // of the corners' picture
constexpr uint32_t kPeopleRows = 96;            // the last of it, for people
constexpr uint32_t kKeptRows = kHigh - kPeopleRows;
constexpr uint32_t kLargest = kWide * 128;  // corners of one shape
constexpr float kPeopleNear = 60;           // metres from the camera: farther off a person's shadow is a dot
constexpr size_t kMostCut = 60000;          // of what is cut by the holes of its picture, if none were holes
constexpr float kLeafy = 0.25f;             // of a block's draw that has holes, for trees and railings
constexpr size_t kMost = 250;               // things drawn at once, as many as a pass has room for
constexpr uint64_t kLongAgo = 120;          // frames without a view: another place, or it was switched off

// D3DTRANSFORMSTATETYPE, and where cars and wheels have their matrix, already with the camera's: rows of x, y, z and w
constexpr size_t kWorld = 256, kProgramMatrix = 96 + 4;

struct Shape {
    uint32_t first = 0, count = 0;  // corners
    Vec3 middle{};                  // of its box, which they are kept from: their numbers are small ones
    float around = 0;
};
struct Thing {
    float rows[12];
    uint64_t shape;
};
struct Drawn {  // as the shader has it
    float rows[12];
    float first, from, count, unused;  // of its corners, and among those of the pass
};
struct Constants {
    float side[3], half;
    float over[3], things;
    float sun[3], unused0;
    float middle[3], unused1;
    Drawn drawn[kMost];
};
static_assert(sizeof(Constants) <= gpu::kPassBytes);
struct Copy {
    float first, unused[3];
};

const char* const kHlsl = R"(
cbuffer B : register(b1) {
    float3 side; float half_;
    float3 over; float things;
    float3 sun; float un0;
    float3 middle; float un1;
    float4 thing[1000];
};
Texture2D<float4> corners : register(t0);

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 clear(float4 p : SV_Position) : SV_Target { return NOTHING; }
// new corners, from a picture of their own; `side.x` is the row they go to
float4 keep(float4 p : SV_Position) : SV_Target { return corners.Load(int3(int(p.x), int(p.y) - int(side.x), 0)); }

struct Out {
    float4 at : SV_Position;
    float height : HEIGHT;
};
Out place(uint id : SV_VertexID) {
    // the last thing that begins at this corner or before
    int low = 0, high = int(things) - 1;
    while (low < high) {
        int half_way = (low + high + 1) / 2;
        if (thing[half_way * 4 + 3].y <= float(id)) low = half_way; else high = half_way - 1;
    }
    float4 what = thing[low * 4 + 3];
    uint corner = uint(what.x) + id - uint(what.y);
    float4 own = float4(corners.Load(int3(corner % WIDE, corner / WIDE, 0)).xyz, 1);
    float3 to = float3(dot(thing[low * 4], own), dot(thing[low * 4 + 1], own), dot(thing[low * 4 + 2], own)) - middle;
    Out o;
    o.at = float4(dot(to, side) / half_, dot(to, over) / half_, 0.5, 1);
    o.height = dot(to, sun);
    return o;
}
float4 height(Out i) : SV_Target { return i.height; }
)";

const std::string& Source() {
    static const std::string source =
        "#define NOTHING " + std::to_string(kNothing) + "\n#define WIDE " + std::to_string(kWide) + "\n" + kHlsl;
    return source;
}

std::unordered_map<uint64_t, Shape> g_shapes;
std::vector<std::array<uint16_t, 4>> g_new;  // corners not in the picture yet
uint32_t g_rows = 0;                         // of it that are full
gpu::Picture *g_corners = nullptr, *g_map = nullptr;

std::vector<Thing> g_moving;          // cars, of this view
std::unordered_set<uint64_t> g_seen;  // their shapes and places: some are drawn more than once
struct Person {
    Thing thing;
    Shape shape;
};
std::vector<Person> g_people;                   // of this view
std::vector<std::array<uint16_t, 4>> g_bodies;  // their corners
std::unordered_map<uint32_t, std::vector<Thing>> g_learned;
uint32_t g_learning = 0, g_drawn = 0;  // and its draws
bool g_block = false;                  // it is one of the city's
Camera g_camera{};
bool g_open = false;  // a view is being drawn
uint32_t g_target = 0;
uint64_t g_frame = 0;

uint16_t Half(float f) {
    uint32_t bits;
    std::memcpy(&bits, &f, sizeof(bits));
    const int exponent = int(bits >> 23 & 0xFF) - 112;
    if (exponent <= 0) return 0;
    if (exponent >= 31) return 0x7BFF;
    return uint16_t((bits >> 16 & 0x8000) | uint32_t(exponent) << 10 | (bits >> 13 & 0x3FF));
}

struct Corner {
    Vec3 at;
    float uv[2];
};
Corner Between(const Corner& a, const Corner& b) {
    return {(a.at + b.at) * 0.5f, {(a.uv[0] + b.uv[0]) / 2, (a.uv[1] + b.uv[1]) / 2}};
}

// The parts of a triangle that its picture leaves no hole in: leaves throw the shadow of their own shape, and the pass
// needs no picture for it
void Solid(const picture_holes::Mask& mask, const Corner (&c)[3], int deeper, std::vector<Vec3>& out) {
    constexpr float kFinest = 7;  // pixels of the picture
    const float open = picture_holes::Open(mask, c[0].uv, c[1].uv, c[2].uv);
    if (open >= 0.98f) return;
    if (open <= 0.04f || !deeper || picture_holes::Across(mask, c[0].uv, c[1].uv, c[2].uv) < kFinest) {
        if (open < 0.5f)
            for (const Corner& corner : c) out.push_back(corner.at);
        return;
    }
    const Corner ab = Between(c[0], c[1]), bc = Between(c[1], c[2]), ca = Between(c[2], c[0]);
    Solid(mask, {c[0], ab, ca}, deeper - 1, out);
    Solid(mask, {ab, c[1], bc}, deeper - 1, out);
    Solid(mask, {ca, bc, c[2]}, deeper - 1, out);
    Solid(mask, {ab, bc, ca}, deeper - 1, out);
}

// Of a block only what has holes is taken: its walls and its ground are in city_shade.cpp's picture
bool Read(const gpu::State& s, const gpu::Assembled& a, uint32_t flags, float hole, bool leafy,
          std::vector<Vec3>& out) {
    static ray_mesh::Mesh mesh;
    if (!ray_mesh::Read(a, nullptr, mesh)) return false;
    const bool holed = flags & rays::kSeeThrough;
    const picture_holes::Mask* mask = holed ? picture_holes::Of(s, hole) : nullptr;
    // a picture that can't be read, as those of glows: nothing is known of its shape
    if (holed && !mask && !(s.vs_handle & 1)) return false;
    if (mask && !picture_holes::Any(*mask)) mask = nullptr;
    // times a triangle is cut in four: fewer in groves of palms, which have a thousand and more
    int deeper = 0;
    for (size_t each = kMostCut / mesh.triangles.size(); each >= 4 && deeper < 5; each /= 4) deeper++;
    if (leafy && !mask) return false;
    out.clear();
    float holes = 0, whole = 0;  // square metres
    for (size_t i = 0; i + 2 < mesh.triangles.size(); i += 3) {
        Corner c[3];
        for (size_t k = 0; k < 3; k++) {
            const rays::Vertex& v = mesh.vertices[mesh.triangles[i + k]];
            c[k] = {{v.place[0], v.place[1], v.place[2]}, {v.uv[0], v.uv[1]}};
        }
        if (leafy) {
            const Vec3 x = c[1].at - c[0].at, y = c[2].at - c[0].at;
            const float size = std::sqrt(std::max(Dot(x, x) * Dot(y, y) - Dot(x, y) * Dot(x, y), 0.0f));
            whole += size;
            if (picture_holes::Holed(*mask, c[0].uv, c[1].uv, c[2].uv)) holes += size;
        }
        if (mask) {
            Solid(*mask, c, deeper, out);
        } else {
            for (const Corner& corner : c) out.push_back(corner.at);
        }
        if (out.size() > kLargest) return false;
    }
    return !leafy || holes > whole * kLeafy;
}

// adds the corners to those that go into the picture from a row on
Shape Pack(const std::vector<Vec3>& corners, uint32_t row, std::vector<std::array<uint16_t, 4>>& to) {
    Shape shape{.first = row * kWide + uint32_t(to.size()), .count = uint32_t(corners.size())};
    if (!corners.empty()) {
        Vec3 low = corners[0], high = low;
        for (const Vec3& c : corners) {
            for (size_t k = 0; k < 3; k++) low[k] = std::min(low[k], c[k]), high[k] = std::max(high[k], c[k]);
        }
        shape.middle = (low + high) * 0.5f;
        shape.around = std::sqrt(Dot(high - low, high - low)) / 2;
    }
    for (const Vec3& corner : corners) {
        const Vec3 off = corner - shape.middle;
        to.push_back({Half(off[0]), Half(off[1]), Half(off[2]), 0});
    }
    return shape;
}

// its corners go to the picture with the next pass; false when there is no room
bool Keep(uint64_t key, const std::vector<Vec3>& corners) {
    if (g_rows * size_t(kWide) + g_new.size() + corners.size() > size_t(kKeptRows) * kWide) return false;
    g_shapes.emplace(key, Pack(corners, g_rows, g_new));
    return true;
}

void ForgetAll() {
    g_shapes.clear();
    g_new.clear();
    g_rows = 0;
    g_moving.clear();
    g_seen.clear();
    g_people.clear();
    g_bodies.clear();
    g_learned.clear();
    g_learning = 0;
    ray_blocks::ForgetAll();
}

// where the draw's corners stand in the world, as rows
void Place(const gpu::State& s, float out[12]) {
    if (!(s.vs_handle & 1)) {
        const auto& m = s.transforms[kWorld];
        for (size_t r = 0; r < 3; r++)
            for (size_t c = 0; c < 4; c++) out[r * 4 + c] = m[c * 4 + r];
        return;
    }
    const auto* m = &s.vsc[kProgramMatrix];
    const Camera& c = g_camera;
    for (size_t i = 0; i < 4; i++) {
        const float right = m[0][i] * c.wide, up = m[1][i] * c.high, back = -m[3][i];
        for (size_t r = 0; r < 3; r++)
            out[r * 4 + i] = c.right[r] * right + c.up[r] * up + c.back[r] * back + (i == 3 ? c.place[r] : 0);
    }
}

// a person as it stands now
void AddPerson(const gpu::Assembled& a, ray_mesh::Bones bones, const Thing& thing) {
    static ray_mesh::Mesh mesh;
    static std::vector<Vec3> corners;
    if (!ray_mesh::Read(a, bones, mesh)) return;
    if (g_bodies.size() + mesh.triangles.size() > size_t(kPeopleRows) * kWide) return;
    corners.clear();
    for (const uint32_t vertex : mesh.triangles) {
        const rays::Vertex& v = mesh.vertices[vertex];
        corners.push_back({v.place[0], v.place[1], v.place[2]});
    }
    g_people.push_back({thing, Pack(corners, kKeptRows, g_bodies)});
}

// into the picture from a row on, in one go for all of them; how many rows they took, 0 when it could not
uint32_t Put(gpu::RenderContext& context, std::vector<std::array<uint16_t, 4>>& corners, uint32_t row) {
    const uint32_t rows = uint32_t((corners.size() + kWide - 1) / kWide);
    corners.resize(size_t(rows) * kWide);
    gpu::Picture* made = context.MakePicture(kWide, rows, DXGI_FORMAT_R16G16B16A16_FLOAT, corners.data(), kWide * 8);
    if (!made) return 0;
    Copy c{.first = float(row)};
    const bool sent = context.RunPass({.hlsl = Source().c_str(),
                                       .ps = "keep",
                                       .in = {made},
                                       .constants = &c,
                                       .bytes = sizeof(c),
                                       .rect = {0, int32_t(row), int32_t(kWide), int32_t(row + rows)}},
                                      *g_corners);
    context.ReleasePicture(made);
    corners.clear();
    return sent ? rows : 0;
}

bool Send(gpu::RenderContext& context) {
    if (!g_corners) g_corners = context.MakePicture(kWide, kHigh, DXGI_FORMAT_R16G16B16A16_FLOAT);
    if (!g_corners) return false;
    if (!g_new.empty()) {
        const uint32_t rows = Put(context, g_new, g_rows);
        if (!rows) return false;
        g_rows += rows;
    }
    if (!g_bodies.empty() && !Put(context, g_bodies, kKeptRows)) g_people.clear();
    return true;
}

}  // namespace

namespace sun_casters {

bool Wanted() { return effects::g_sun_shadows && !ray_tracing::Shadows() && sky_light::Wanted(); }

void SendBegin(const Camera& camera) {
    d3d::Post(scene::kSunCasters, reinterpret_cast<const float*>(&camera), sizeof(camera) / sizeof(float));
}

void Begin(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    if (count != sizeof(g_camera) / sizeof(float)) return;
    const uint64_t frame = context.Presents();
    // or it is nearly full: what is near comes back in a second
    if (frame > g_frame + kLongAgo || g_rows > kKeptRows - kLargest / kWide) ForgetAll();
    g_frame = frame;
    std::memcpy(&g_camera, values, sizeof(g_camera));
    g_target = state.rt.data;
    g_moving.clear();
    g_seen.clear();
    g_people.clear();
    g_bodies.clear();
    g_open = true;
}

void Draw(const gpu::State& s, const gpu::Assembled& a) {
    if (!g_open || s.rt.data != g_target) return;
    // what the city is drawn with has no directions of its surfaces: its light is painted
    constexpr uint32_t kNormals = 1u << 2;
    const bool car = ((s.vs_handle & 1) && (a.regs & kNormals)) || mod_objects::Drawing();
    if (!car && !g_learning) return;  // of the city, which is learned by itself
    g_drawn++;
    uint32_t flags = 0;
    float hole = 0;
    if (!ray_mesh::Solid(s, flags, hole)) return;
    const ray_mesh::Bones bones = ray_mesh::FindBones(s, a);
    if (bones && g_learning) return;
    const uint64_t key = ray_mesh::Key(a, bones);
    if (!key) return;
    Thing thing{.shape = key};
    Place(s, thing.rows);
    if (!g_learning && !g_seen.insert(gpu::Hash(thing.rows, sizeof(thing.rows), key)).second) return;
    if (bones || mod_objects::Bends()) {
        const float* const m = thing.rows;
        // the matrices of a person's bones place it in the world by themselves
        const Vec3 at = bones ? Vec3{bones[0][3], bones[1][3], bones[2][3]} : Vec3{m[3], m[7], m[11]},
                   to = at - g_camera.place;
        if (!bones || Dot(to, to) < kPeopleNear * kPeopleNear) AddPerson(a, bones, thing);
        return;
    }
    if (!g_shapes.contains(key)) {
        static std::vector<Vec3> corners;
        if (!Read(s, a, flags, hole, g_learning && g_block, corners)) corners.clear();  // not to be read again
        if (!Keep(key, corners)) return;
    }
    if (!g_shapes[key].count) return;
    (g_learning ? g_learned[g_learning] : g_moving).push_back(thing);
}

void Learn(const float* values, uint32_t count, bool answers) {
    ray_blocks::Order o;
    if (count != sizeof(o) / sizeof(float)) return;
    std::memcpy(&o, values, sizeof(o));
    if (o.what == ray_blocks::Order::kForget) {
        g_learned.erase(o.block);
    } else if (o.what == ray_blocks::Order::kLearn) {
        g_learned.erase(o.block);
        g_learning = g_open ? o.block : 0;
        g_block = o.prop == 0;
        g_drawn = 0;
    } else {
        const uint32_t block = std::exchange(g_learning, 0);
        if (answers) ray_blocks::Answer(o.block, block && g_drawn);
    }
}

bool Learning() { return g_learning != 0; }

gpu::Picture* Find(gpu::RenderContext& context, const Vec3& way, Map& map) {
    map = {};
    if (!std::exchange(g_open, false)) return nullptr;
    if (!Send(context) || !view::Ensure(context, g_map, kSide, kSide, DXGI_FORMAT_R32_FLOAT)) return nullptr;

    static Constants c;
    const float flat = std::hypot(way[0], way[2]);
    const Vec3 side = {way[2] / flat, 0, -way[0] / flat};
    const Vec3 over = {way[1] * side[2] - way[2] * side[1], way[2] * side[0] - way[0] * side[2],
                       way[0] * side[1] - way[1] * side[0]};
    const float level = std::max(std::hypot(g_camera.back[0], g_camera.back[2]), 0.01f);
    Vec3 middle = g_camera.place + Vec3{-g_camera.back[0] / level, 0, -g_camera.back[2] / level} * kAhead;
    // by whole texels, or edges would crawl as the camera goes
    constexpr float kTexel = 2 * kHalf / kSide;
    const float x = Dot(middle, side), y = Dot(middle, over);
    middle = middle + side * (std::floor(x / kTexel) * kTexel - x) + over * (std::floor(y / kTexel) * kTexel - y);
    std::ranges::copy(side, c.side);
    std::ranges::copy(over, c.over);
    std::ranges::copy(way, c.sun);
    std::ranges::copy(middle, c.middle);
    c.half = kHalf;

    gpu::PassInfo pass{.hlsl = Source().c_str(), .ps = "clear", .constants = &c, .bytes = offsetof(Constants, drawn)};
    if (!context.RunPass(pass, *g_map)) return nullptr;
    pass.vs = "place";
    pass.ps = "height";
    pass.in[0] = g_corners;
    pass.blend = gpu::PassBlend::Max;
    pass.vertex_reads = true;
    size_t things = 0;
    uint32_t corners = 0;
    const auto draw = [&] {
        c.things = float(things);
        pass.vertices = corners;
        pass.bytes = offsetof(Constants, drawn) + things * sizeof(Drawn);
        if (things) context.RunPass(pass, *g_map);
        things = 0;
        corners = 0;
    };
    const auto put = [&](const Thing& t, const Shape& shape) {
        Drawn& d = c.drawn[things];
        Vec3 at;
        float larger = 0;
        for (size_t r = 0; r < 3; r++) {
            const float* row = t.rows + r * 4;
            at[r] = row[0] * shape.middle[0] + row[1] * shape.middle[1] + row[2] * shape.middle[2] + row[3];
            larger = std::max(larger, row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
            std::copy(row, row + 3, d.rows + r * 4);
            d.rows[r * 4 + 3] = at[r];
        }
        const float reach = kHalf + shape.around * std::sqrt(larger) * 1.8f;
        if (std::abs(Dot(at - middle, side)) > reach || std::abs(Dot(at - middle, over)) > reach) return;
        d.first = float(shape.first);
        d.from = float(corners);
        d.count = float(shape.count);
        corners += shape.count;
        if (++things == kMost) draw();
    };
    const auto add = [&](const Thing& t) {
        const auto found = g_shapes.find(t.shape);
        if (found != g_shapes.end() && found->second.count) put(t, found->second);
    };
    for (const Thing& t : g_moving) add(t);
    for (const Person& p : g_people) put(p.thing, p.shape);
    for (const auto& [_, parts] : g_learned)
        for (const Thing& t : parts) add(t);
    draw();
    std::ranges::copy(side, map.side);
    std::ranges::copy(over, map.over);
    std::ranges::copy(middle, map.middle);
    map.half = kHalf;
    return g_map;
}

void Reset() {
    g_corners = g_map = nullptr;
    g_open = false;
    ForgetAll();
}

}  // namespace sun_casters
