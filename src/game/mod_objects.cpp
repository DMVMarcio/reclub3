#include "game/mod_objects.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>

#include "common/ray_tracing.h"
#include "core/log.h"
#include "game/guest_texture.h"
#include "game/kept_state.h"
#include "game/sun_casters.h"
#include "game/sun_moon.h"
#include "kernel/memory.h"
#include "modding/objects.h"
#include "xdk/d3d8.h"

using namespace kernel;
using model::Matrix;
using scene::Dot;
using scene::Vec3;
using scene::operator+, scene::operator-, scene::operator*;

namespace {

constexpr uint32_t kDrawIndexedUp = 0x4176E0;  // stdcall(primitive, count, indices, vertices, stride)
constexpr uint32_t kTriangles = 5;
constexpr uint32_t kPlaceNormalColourTexture = 0x152;  // D3DFVF_XYZ | NORMAL | DIFFUSE | TEX1, as model::Vertex lies
constexpr size_t kWorld = 256;                         // of gpu::State's matrices
static_assert(sizeof(model::Vertex) == 36);

constexpr size_t kPlace = 0, kNormal = 2, kColour = 3, kCoordinates = 9;  // the registers of its parts
constexpr size_t kPiecesKept = 8;  // frames for which the renderer may still draw what was sent

// the light an object stands in, before the sun, the lamps and the shadows that come over the whole picture: the city's
// own is painted on its walls, about as bright at each hour
struct Hour {
    Vec3 sky, street;
    float sun;  // share of the sunlight that comes before sky_light.cpp adds its own
};
constexpr Hour kHours[] = {{{0.62f, 0.60f, 0.64f}, {0.34f, 0.31f, 0.30f}, 0.30f},
                           {{0.30f, 0.33f, 0.42f}, {0.17f, 0.17f, 0.19f}, 0.12f},
                           {{0.60f, 0.52f, 0.52f}, {0.36f, 0.28f, 0.25f}, 0.30f}};
constexpr uint32_t kConditions = 0x53F2E0, kHour = 0x4;

// a piece that goes to the renderer instead of the triangle that stands for it
struct Piece {
    std::shared_ptr<const model::Model> model;
    const model::Part* part = nullptr;
    std::shared_ptr<const std::vector<model::Vertex>> bent;  // where its bones have it now, or none
    uint64_t name = 0;                                       // of its corners
    float registers[8][4] = {};
};

std::mutex g_lock;
std::deque<std::shared_ptr<const Piece>> g_pieces;  // by number from g_first on
std::deque<uint32_t> g_sent;                        // how many in each of the last frames
uint32_t g_first = 1;
std::shared_ptr<const Piece> g_piece;  // the render thread's

struct Bent {
    uint32_t moved = 0;
    std::vector<std::shared_ptr<const std::vector<model::Vertex>>> parts;
};
std::map<uint32_t, Bent> g_bent;  // by object

// pictures: a small texture of the console's stands for each, told by what it holds
struct Stub {
    std::shared_ptr<const model::Model> model;
    int picture;
    guest_texture::Texture texture;
};
std::map<std::pair<const model::Model*, int>, std::unique_ptr<Stub>> g_stubs;
std::mutex g_pictures_lock;
std::map<uint32_t, Stub*> g_by_data;  // the address of its pixels
std::map<uint64_t, Stub*> g_by_key;
std::atomic<uint32_t> g_pictures = 0;
constexpr uint32_t kStubSide = 8;

uint32_t g_triangle = 0;  // three corners and three indices in the console's memory

uint32_t TextureOf(const std::shared_ptr<const model::Model>& model, int picture) {
    auto& stub = g_stubs[{picture < 0 ? nullptr : model.get(), picture}];
    if (!stub) {
        static uint32_t number = 0;
        stub = std::make_unique<Stub>(Stub{picture < 0 ? nullptr : model, picture, {}});
        if (!guest_texture::Fit(stub->texture, kStubSide, kStubSide)) return 0;
        std::vector<uint32_t> pixels(kStubSide * kStubSide, 0xFFFFFFFF);
        if (picture >= 0) {
            number++;
            for (uint32_t i = 0; i < pixels.size(); i++)
                pixels[i] = 0xFF000000 | (number * 2654435761u >> (i % 8)) ^ i * 0x01030Bu;
            std::lock_guard lock(g_pictures_lock);
            g_by_data[mem::PhysicalFromVirtual(stub->texture.data)] = stub.get();
            g_pictures++;
        }
        guest_texture::Write(stub->texture, pixels);
    }
    return stub->texture.header;
}

// each half as large as the one before, averaged as light
std::vector<gpu::texturedumper::Level> Levels(const model::Picture& picture) {
    std::vector<gpu::texturedumper::Level> out;
    gpu::texturedumper::Level level{.px = picture.rgba, .pitch = picture.w * 4};
    for (size_t i = 0; i + 3 < level.px.size(); i += 4) std::swap(level.px[i], level.px[i + 2]);  // to B, G, R, A
    uint32_t w = picture.w, h = picture.h;
    static const std::array<float, 256> light = [] {
        std::array<float, 256> t{};
        for (size_t i = 0; i < t.size(); i++) t[i] = std::pow(float(i) / 255, 2.2f);
        return t;
    }();
    while (true) {
        out.push_back(std::move(level));
        if (w == 1 && h == 1) return out;
        const gpu::texturedumper::Level& from = out.back();
        const uint32_t nw = std::max(w / 2, 1u), nh = std::max(h / 2, 1u);
        level = {.px = std::vector<uint8_t>(size_t(nw) * nh * 4), .pitch = nw * 4};
        for (uint32_t y = 0; y < nh; y++)
            for (uint32_t x = 0; x < nw; x++) {
                const uint32_t x0 = std::min(x * 2, w - 1), x1 = std::min(x0 + 1, w - 1), y0 = std::min(y * 2, h - 1),
                               y1 = std::min(y0 + 1, h - 1);
                const uint8_t* four[] = {&from.px[(size_t(y0) * w + x0) * 4], &from.px[(size_t(y0) * w + x1) * 4],
                                         &from.px[(size_t(y1) * w + x0) * 4], &from.px[(size_t(y1) * w + x1) * 4]};
                uint8_t* to = &level.px[(size_t(y) * nw + x) * 4];
                for (size_t c = 0; c < 3; c++) {
                    const float sum = light[four[0][c]] + light[four[1][c]] + light[four[2][c]] + light[four[3][c]];
                    to[c] = uint8_t(std::pow(sum / 4, 1 / 2.2f) * 255 + 0.5f);
                }
                to[3] = uint8_t((four[0][3] + four[1][3] + four[2][3] + four[3][3] + 2) / 4);
            }
        w = nw, h = nh;
    }
}

// the corners of a part that bones carry, made again when these have moved
std::shared_ptr<const std::vector<model::Vertex>> BentPart(const modding::Object& o, size_t part) {
    Bent& bent = g_bent[o.id];
    if (bent.moved != o.moved || bent.parts.size() != o.model->parts.size()) {
        bent.moved = o.moved;
        bent.parts.assign(o.model->parts.size(), nullptr);
    }
    auto& out = bent.parts[part];
    if (!out) {
        auto made = std::make_shared<std::vector<model::Vertex>>();
        model::Bend(*o.model, o.model->parts[part], o.nodes, *made);
        out = std::move(made);
    }
    return out;
}

class CityState : public KeptState {
public:
    CityState() {
        constexpr uint32_t kSmooth = 0x1D01, kSolid = 0x1B02, kAtMost = 0x203, kGreater = 0x204, kAdd = 0x8006,
                           kAll = 0x01010101;
        Simple(gpu::kMAlphaFunc, kGreater);
        Simple(gpu::kMBlendOp, kAdd);
        Simple(gpu::kMZFunc, kAtMost);
        Simple(gpu::kMShadeMode, kSmooth);
        Simple(gpu::kMColorWriteEnable, kAll);
        Simple(gpu::kMPsCombinerCount, 0);
        for (uint32_t off : {gpu::kRsLighting, gpu::kRsSpecularEnable, gpu::kRsStencilEnable}) Render(off, 0);
        Render(gpu::kRsZEnable, 1);
        Render(gpu::kRsFillMode, kSolid);
        constexpr uint32_t kWrap = 1, kLinear = 2;
        OneTexture(kWrap, kLinear);
        state_.ps = nullptr;
        state_.vs = nullptr;
        state_.vs_handle = kPlaceNormalColourTexture;
        state_.scissor_count = 0;
    }
    void Look(const model::Material& m, bool fades, bool glows, bool flipped) {
        constexpr uint32_t kOne = 1, kZero = 0, kSrcAlpha = 0x302, kInvSrcAlpha = 0x303, kClockwise = 0x900,
                           kCounter = 0x901;
        const bool blends = fades || m.blends;
        Simple(gpu::kMAlphaTestEnable, m.cutoff > 0 || blends);
        Simple(gpu::kMAlphaRef, m.cutoff > 0 ? uint32_t(m.cutoff * 255) : 0);
        Simple(gpu::kMBlendEnable, blends || glows);
        Simple(gpu::kMSrcBlend, blends ? kSrcAlpha : kOne);
        Simple(gpu::kMDestBlend, glows ? kOne : blends ? kInvSrcAlpha : kZero);
        Simple(gpu::kMZWriteEnable, !glows && !m.blends);
        gpu::MarkAllSimple();
        Render(gpu::kRsCullMode, m.two_sided ? 0 : flipped ? kCounter : kClockwise);
    }
    void Place(const Matrix& m) {
        auto& world = state_.transforms[kWorld];
        for (size_t r = 0; r < 3; r++)
            for (size_t c = 0; c < 4; c++) world[c * 4 + r] = m.rows[r][c];
        world[3] = world[7] = world[11] = 0, world[15] = 1;
    }
    void Texture(uint32_t header) { state_.textures = {header, 0, 0, 0}; }
};

void Post(X86Context& ctx, std::shared_ptr<const Piece> piece) {
    uint32_t number;
    {
        std::lock_guard lock(g_lock);
        number = g_first + uint32_t(g_pieces.size());
        g_pieces.push_back(std::move(piece));
        g_sent.back()++;
    }
    float value;
    std::memcpy(&value, &number, sizeof(value));
    d3d::Post(scene::kModPiece, &value, 1);
    constexpr uint32_t kIndices = 3 * sizeof(model::Vertex);
    CallGuest(ctx, kDrawIndexedUp, {kTriangles, 3, g_triangle + kIndices, g_triangle, uint32_t(sizeof(model::Vertex))});
}

struct Round {
    Vec3 middle;
    float radius;
};
Round Around(const modding::Object& o, const Matrix& world) {
    const Vec3 half = (o.model->high - o.model->low) * 0.5f;
    const float size = std::max({std::abs(o.size[0]), std::abs(o.size[1]), std::abs(o.size[2])});
    // it may reach farther as it moves than as it stands
    return {model::Apply(world, (o.model->low + o.model->high) * 0.5f),
            std::sqrt(Dot(half, half)) * size * 1.5f + 0.1f};
}

bool Shown(const modding::Object& o, const Round& around, const scene::Camera& camera) {
    const Vec3 to = around.middle - camera.place;
    const float away = std::sqrt(Dot(to, to)) - around.radius;
    const float far = o.far > 0 ? o.far : std::clamp(around.radius * 180, 120.0f, 4000.0f);
    if (away > far) return false;
    constexpr float kCasts = 150;  // metres from which a shadow or a reflection still comes into the picture
    if (away < kCasts && (ray_tracing::Any() || sun_casters::Wanted())) return true;
    const float ahead = -Dot(to, camera.back), across = std::abs(Dot(to, camera.right)),
                up = std::abs(Dot(to, camera.up));
    return ahead > -around.radius && across - ahead * camera.wide < around.radius * std::hypot(1.0f, camera.wide) &&
           up - ahead * camera.high < around.radius * std::hypot(1.0f, camera.high);
}

void SendObject(X86Context& ctx, CityState& state, const modding::Object& o, const Matrix& world, bool blended) {
    static const model::Material plain;
    const uint32_t conditions = R32(kConditions), hour = conditions ? std::min(R32(conditions + kHour), 2u) : 0;
    const Hour& light = kHours[hour];
    const auto sun = sun_moon::Now();
    const bool fades = o.tint[3] < 1;
    for (size_t p = 0; p < o.model->parts.size(); p++) {
        const model::Part& part = o.model->parts[p];
        const model::Material& m = part.material < 0 ? plain : o.model->materials[size_t(part.material)];
        if ((m.blends || fades) != blended) continue;
        const Matrix at = part.skin >= 0 ? world : world * o.nodes[size_t(part.node)];
        Piece piece{
            .model = o.model, .part = &part, .name = uint64_t(reinterpret_cast<uintptr_t>(part.vertices.data()))};
        if (part.skin >= 0) piece.bent = BentPart(o, p);
        const auto put = [&](size_t i, const Vec3& v, float w) {
            for (size_t c = 0; c < 3; c++) piece.registers[i][c] = v[c];
            piece.registers[i][3] = w;
        };
        // normals turn as the places do, but for a size that differs along the axes: then as its inverse
        for (size_t c = 0; c < 3; c++) {
            const Vec3 axis{at.rows[0][c], at.rows[1][c], at.rows[2][c]};
            const float size = std::max(Dot(axis, axis), 1e-12f);
            for (size_t r = 0; r < 3; r++) piece.registers[4 + r][c] = at.rows[r][c] / size;
        }
        const float (&a)[3][4] = at.rows;
        const bool flipped = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
                                 a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                                 a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]) <
                             0;
        put(0, light.sky, 0);
        put(1, light.street, 0);
        put(2, sun.way, 0);
        put(3, sun.colour * (sun.light * light.sun), 0);
        put(7, {m.colour[0] * o.tint[0], m.colour[1] * o.tint[1], m.colour[2] * o.tint[2]}, m.colour[3] * o.tint[3]);
        state.Place(at);
        state.Texture(TextureOf(o.model, m.picture));
        state.Look(m, fades, false, flipped);
        Post(ctx, std::make_shared<Piece>(piece));
        const Vec3 glow = m.glow + Vec3{m.colour[0], m.colour[1], m.colour[2]} * o.glow;
        if (glow[0] + glow[1] + glow[2] <= 0.004f) continue;
        // what shines by itself, once more and added
        put(0, {1, 1, 1}, 0), put(1, {1, 1, 1}, 0), put(3, {}, 0);
        put(7, glow, o.tint[3] * m.colour[3]);
        state.Texture(TextureOf(o.model, m.glow_picture >= 0 ? m.glow_picture : o.glow > 0 ? m.picture : -1));
        state.Look(m, fades, true, flipped);
        Post(ctx, std::make_shared<Piece>(piece));
    }
}

bool Prepare() {
    if (g_triangle) return true;
    constexpr uint32_t kBytes = 3 * sizeof(model::Vertex) + 3 * sizeof(uint16_t);
    g_triangle = mem::AllocContiguous(kBytes, 0, 0xFFFFFFFF, 0x1000);
    if (!g_triangle) return false;
    mem::LeaveOut(kBytes);
    auto* corners = static_cast<model::Vertex*>(HostPtr(g_triangle));
    for (int i = 0; i < 3; i++)
        corners[i] = {{float(i == 1), float(i == 2), 0}, {0, 0, 1}, 0xFFFFFFFF, {float(i == 1), float(i == 2)}};
    auto* indices = reinterpret_cast<uint16_t*>(corners + 3);
    for (uint16_t i = 0; i < 3; i++) indices[i] = i;
    return true;
}

// what a mod took away: its pictures go once the renderer is done with them
void Forget() {
    std::erase_if(g_bent, [](const auto& b) { return !modding::FindObject(b.first); });
}

}  // namespace

namespace mod_objects {

bool Any() { return !modding::All().empty(); }

void Send(X86Context& ctx, const scene::Camera& camera) {
    if (!Any()) {
        if (!g_bent.empty()) g_bent.clear();
        return;
    }
    if (!Prepare()) return;
    Forget();
    {
        std::lock_guard lock(g_lock);
        g_sent.push_back(0);
        while (g_sent.size() > kPiecesKept) {
            for (uint32_t i = 0; i < g_sent.front(); i++) g_pieces.pop_front();
            g_first += g_sent.front();
            g_sent.pop_front();
        }
    }
    struct Seen {
        const modding::Object* object;
        Matrix world;
        float away;
    };
    std::vector<Seen> seen;
    for (const modding::Object& o : modding::All()) {
        if (!o.shown || o.nodes.empty() || o.tint[3] <= 0) continue;
        const Matrix world = o.World();
        const Round around = Around(o, world);
        const Vec3 to = around.middle - camera.place;
        if (Shown(o, around, camera)) seen.push_back({&o, world, Dot(to, to)});
    }
    if (seen.empty()) return;
    std::ranges::sort(seen, std::greater<>(), &Seen::away);
    {
        CityState state;
        for (auto it = seen.rbegin(); it != seen.rend(); ++it) SendObject(ctx, state, *it->object, it->world, false);
        for (const Seen& s : seen) SendObject(ctx, state, *s.object, s.world, true);
    }
    const float none = 0;
    d3d::Post(scene::kModPiece, &none, 1);
}

void AddLights(std::vector<light_sources::Light>& out) {
    for (const modding::OwnedLight& l : modding::Lights())
        out.push_back({.place = l.place,
                       .reach = l.reach,
                       .colour = l.colour,
                       .city = 1,
                       .cone = light_sources::kAllAround,
                       .ground = 1,
                       .core = l.reach * 0.1f,
                       .casts = light_sources::kThrough});
}

std::vector<Moving> Moved() {
    std::vector<Moving> out;
    for (const modding::Object& o : modding::All()) {
        if (!o.shown || Dot(o.velocity, o.velocity) < 1e-4f) continue;
        const Matrix m = o.World();
        Moving moving{.id = o.id, .place = o.place, .low = o.model->low, .high = o.model->high};
        for (size_t i = 0; i < 3; i++) {
            const float size = std::abs(o.size[i]) > 1e-4f ? o.size[i] : 1e-4f;
            moving.axes[i] = {m.rows[0][i] / size, m.rows[1][i] / size, m.rows[2][i] / size};
            moving.low[i] *= size, moving.high[i] *= size;
            if (moving.low[i] > moving.high[i]) std::swap(moving.low[i], moving.high[i]);
        }
        out.push_back(moving);
    }
    return out;
}

void Begin(const float* values, uint32_t count) {
    g_piece = nullptr;
    uint32_t number = 0;
    if (count) std::memcpy(&number, values, sizeof(number));
    if (!number) return;
    std::lock_guard lock(g_lock);
    if (number >= g_first && number - g_first < g_pieces.size()) g_piece = g_pieces[number - g_first];
}

bool Drawing() { return g_piece != nullptr; }
bool Bends() { return g_piece && g_piece->bent; }

void Dress(gpu::Assembled& a) {
    if (!g_piece) return;
    const std::vector<model::Vertex>& corners = g_piece->bent ? *g_piece->bent : g_piece->part->vertices;
    a.vertices.clear();
    a.regs = 1u << kPlace | 1u << kNormal | 1u << kColour | 1u << kCoordinates;
    a.vertex_count = uint32_t(corners.size());
    a.topology = gpu::Topology::Triangles;
    a.strip = false;
    a.decode = 0;
    const auto element = [&](size_t reg, DXGI_FORMAT format, size_t offset) {
        a.elements[reg] = {.format = uint8_t(format), .buffer = 0, .offset = uint16_t(offset)};
    };
    element(kPlace, DXGI_FORMAT_R32G32B32_FLOAT, offsetof(model::Vertex, place));
    element(kNormal, DXGI_FORMAT_R32G32B32_FLOAT, offsetof(model::Vertex, normal));
    element(kColour, DXGI_FORMAT_B8G8R8A8_UNORM, offsetof(model::Vertex, colour));
    element(kCoordinates, DXGI_FORMAT_R32G32_FLOAT, offsetof(model::Vertex, uv));
    const uint32_t bytes = uint32_t(corners.size() * sizeof(model::Vertex));
    a.buffers[0] = {reinterpret_cast<const uint8_t*>(corners.data()), bytes, sizeof(model::Vertex),
                    g_piece->bent ? 0 : g_piece->name, bytes};
    a.buffer_count = 1;
    a.mesh = g_piece->name;
    a.index_src = g_piece->part->indices.data();
    a.index16 = false;
    a.index_count = uint32_t(g_piece->part->indices.size());
    a.base_vertex = 0;
}

void Constants(float (*registers)[4]) {
    if (g_piece) std::memcpy(registers, g_piece->registers, sizeof(g_piece->registers));
}

std::string Vertex(std::string hlsl) {
    const std::string before = "    float4 ip = float4(i.v0.xyz, 1);", colour = "    oD0 = i.v3;";
    const size_t at = hlsl.find(colour);
    if (at == std::string::npos) {
        LOG_FIRST(1, "mod_objects: the shader of a model is not as it was");
        return hlsl;
    }
    hlsl.replace(at, colour.size(),
                 "    float3 faces = normalize(float3(dot(c[4].xyz, i.v2.xyz), dot(c[5].xyz, i.v2.xyz), "
                 "dot(c[6].xyz, i.v2.xyz)) + 1e-9);\n"
                 "    float3 falls = lerp(c[1].rgb, c[0].rgb, faces.y * 0.5 + 0.5) + c[3].rgb * saturate(dot(faces, "
                 "c[2].xyz));\n"
                 "    oD0 = float4(i.v3.rgb * c[7].rgb * falls, i.v3.a * c[7].a);");
    return hlsl;
}

uint32_t PicturesVersion() { return g_pictures; }

bool WantsPicture(uint64_t key, const gpu::TextureDesc& d) {
    if (!g_pictures || d.width != kStubSide || d.height != kStubSide) return false;
    std::lock_guard lock(g_pictures_lock);
    if (g_by_key.contains(key)) return true;
    const auto at = g_by_data.find(mem::PhysicalFromVirtual(d.data));
    if (at == g_by_data.end()) return false;
    g_by_key[key] = at->second;
    return true;
}

bool MakesPicture(uint64_t key) {
    std::lock_guard lock(g_pictures_lock);
    return g_by_key.contains(key);
}

gpu::texturedumper::Lookup MakePicture(uint64_t key, gpu::texturedumper::Image& image) {
    std::shared_ptr<const model::Model> model;
    int picture;
    {
        std::lock_guard lock(g_pictures_lock);
        const Stub* stub = g_by_key.at(key);
        model = stub->model, picture = stub->picture;
    }
    const model::Picture& p = model->pictures[size_t(picture)];
    image.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    image.width = p.w, image.height = p.h;
    image.levels = Levels(p);
    return gpu::texturedumper::Lookup::Ready;
}

}  // namespace mod_objects
