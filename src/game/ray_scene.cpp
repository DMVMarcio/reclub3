#include "game/ray_scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <unordered_map>
#include <vector>

#include "common/ray_tracing.h"
#include "game/ray_mesh.h"
#include "gpu/shaders.h"
#include "raytracing/pass.h"
#include "raytracing/world.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

// D3DTRANSFORMSTATETYPE, and where cars and wheels have their matrix, already with the camera's: rows of x, y, z and w
constexpr size_t kWorld = 256, kProgramMatrix = 96 + 4;
constexpr uint32_t kGreater = 0x204, kAtLeast = 0x206;  // alpha tests
// The city's light is in its textures and colours. That of cars and people is worked out as they are drawn: where the
// picture does not show them they are taken for things in the dark, and paint, whose colour comes from elsewhere, more so
constexpr float kUnlit = 0.25f, kPaint = 0.08f;
constexpr uint32_t kZero = 0, kOne = 1;
constexpr uint32_t kSrcAlpha = 0x302, kInvSrcAlpha = 0x303, kModulate2x = 5, kModulate4x = 6;

constexpr uint32_t kCameraFloats = sizeof(Camera) / sizeof(float);
constexpr uint64_t kKept = 600;    // frames a block out of the picture is kept
constexpr uint32_t kSettled = 30;  // frames drawn before that: a menu makes new shapes for each of its frames
constexpr float kKeptNear = 250;   // metres
constexpr uint64_t kInFlight = rays::kInFlight;
constexpr uint64_t kLongAgo = 120;  // frames without a view: another place was loaded

struct Thing {
    rays::Instance instance;
    rays::ComPtr<ID3D12Resource> texture;
    uint64_t view;  // it was last drawn in
    uint64_t frame;
    uint32_t seen;  // frames drawn in
    bool stays;     // a block of the city, which never moves
    float middle[3];
};

rays::World g_world;
rays::Passes g_passes;
bool g_started = false;

std::unordered_map<uint64_t, Thing> g_things;
Thing* g_drawing = nullptr;  // of the draw going on; the map keeps its things in place
std::optional<Camera> g_camera;
ray_scene::Eye g_eye;
uint32_t g_target = 0;  // the view's picture
uint64_t g_view = 0, g_frame = 0;
bool g_changed = false;  // since the world was last built
rays::Addresses g_addresses;

// whether the draw is something solid, and how its alpha tells where it has holes
bool Solid(const gpu::State& s, uint32_t& flags, float& hole) {
    auto simple = [&](uint32_t method) { return s.simple[method >> 2]; };
    if (!simple(gpu::kMZWriteEnable) || !simple(gpu::kMColorWriteEnable) || !s.rs[gpu::kRsZEnable]) return false;
    uint32_t from = simple(gpu::kMSrcBlend), to = simple(gpu::kMDestBlend);
    if (!simple(gpu::kMBlendEnable) || (from == kOne && to == kZero)) {
        uint32_t test = simple(gpu::kMAlphaFunc), limit = simple(gpu::kMAlphaRef);
        if (simple(gpu::kMAlphaTestEnable) && (test == kGreater || (test == kAtLeast && limit))) {
            flags |= rays::kSeeThrough;
            hole = float(limit) / 255;
        }
        return true;
    }
    // the road, windows and paint: alpha is how much of the reflection under them shows
    if (from == kInvSrcAlpha && to == kSrcAlpha) return true;
    // what is painted over the rest, not light added to it
    flags |= rays::kSeeThrough;
    hole = 0.5f;
    return from == kSrcAlpha && to == kInvSrcAlpha;
}

// where the draw's vertices stand in the world, as rows
void Place(const gpu::State& s, float out[12], bool& stays) {
    stays = false;
    if (!(s.vs_handle & 1)) {
        const auto& m = s.transforms[kWorld];
        stays = true;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 4; c++) {
                out[r * 4 + c] = m[size_t(c * 4 + r)];
                stays = stays && out[r * 4 + c] == (r == c ? 1.0f : 0.0f);
            }
        }
        return;
    }
    const auto* m = &s.vsc[kProgramMatrix];
    const Camera& c = *g_camera;
    for (size_t i = 0; i < 4; i++) {
        float right = m[0][i] * c.wide, up = m[1][i] * c.high, back = -m[3][i];
        for (size_t r = 0; r < 3; r++) {
            out[r * 4 + i] = c.right[r] * right + c.up[r] * up + c.back[r] * back + (i == 3 ? c.place[r] : 0);
        }
    }
}

rays::Native Native(gpu::RenderContext& context) {
    auto lent = context.Native();
    rays::Native out;
    if (!lent.device || !lent.list) return out;
    static_cast<ID3D12Device*>(lent.device)->QueryInterface(IID_PPV_ARGS(&out.device));
    static_cast<ID3D12GraphicsCommandList*>(lent.list)->QueryInterface(IID_PPV_ARGS(&out.list));
    return out;
}

// its memory is taken once an effect asks for it
bool Start(gpu::RenderContext& context) {
    if (g_started) return true;
    rays::Native native = Native(context);
    g_started = native && g_world.Start(native.device.Get()) && g_passes.Start(native.device.Get());
    if (!g_started) ray_tracing::g_available = false;
    return g_started;
}

void Collect(std::vector<rays::Instance>& out) {
    for (auto it = g_things.begin(); it != g_things.end();) {
        const Thing& t = it->second;
        bool keep = t.view == g_view;
        if (!keep && t.stays && t.seen >= kSettled && t.frame + kKept > g_frame) {
            Vec3 to = Vec3{t.middle[0], t.middle[1], t.middle[2]} - g_camera->place;
            keep = Dot(to, to) < kKeptNear * kKeptNear;
        }
        if (!keep) {
            it = g_things.erase(it);
            continue;
        }
        out.push_back(t.instance);
        ++it;
    }
}

}  // namespace

namespace ray_scene {

void SendBegin(const Camera& camera) {
    d3d::Post(scene::kRaysBegin, reinterpret_cast<const float*>(&camera), kCameraFloats);
}

void Begin(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    g_camera.reset();
    g_drawing = nullptr;
    if (count != kCameraFloats || !ray_tracing::Any() || !Start(context)) return;
    uint64_t frame = context.Presents() + kInFlight;
    if (frame > g_frame + kLongAgo) g_things.clear();
    g_frame = frame;
    g_world.NewFrame(frame);
    Camera c;
    std::memcpy(&c, values, sizeof(c));
    g_camera = c;
    g_target = state.rt.data;
    g_view++;
    g_changed = true;
    g_eye = {.view = view::Of(c)};
    std::ranges::copy(c.right, g_eye.right);
    std::ranges::copy(c.up, g_eye.up);
    std::ranges::copy(c.back, g_eye.back);
    std::ranges::copy(c.place, g_eye.place);
}

void Draw(const gpu::State& s, const gpu::Assembled& a) {
    g_drawing = nullptr;
    if (!g_camera || s.rt.data != g_target) return;
    uint32_t flags = rays::kNoTexture;
    float hole = 0;
    if (!Solid(s, flags, hole)) return;
    ray_mesh::Bones bones = ray_mesh::FindBones(s, a);
    uint64_t mesh = ray_mesh::Key(a, bones);
    if (!mesh) return;
    rays::Instance instance{.mesh = mesh, .flags = flags, .bright = 1, .hole = hole};
    bool stays;
    Place(s, instance.world, stays);
    uint64_t key = gpu::Hash(instance.world, sizeof(instance.world), mesh);
    if (!g_world.Has(mesh)) {
        static ray_mesh::Mesh made;
        if (!g_world.Room()) return;
        if (!ray_mesh::Read(a, bones, made)) return;
        g_world.Add(mesh, made.vertices, made.triangles, bones != nullptr);
        if (!g_world.Has(mesh)) return;
    }
    auto it = g_things.find(key);
    if (it == g_things.end()) {
        it = g_things.emplace(key, Thing{.instance = instance, .stays = stays}).first;
        gpu::VertexElement place = a.elements[0];
        std::memcpy(it->second.middle, a.buffers[place.buffer].src + place.offset, sizeof(it->second.middle));
    } else if (it->second.view == g_view) {
        g_drawing = &it->second;  // another pass over the same shape
        return;
    }
    Thing& t = it->second;
    t.view = g_view;
    if (t.frame != g_frame) t.seen++;
    t.frame = g_frame;
    t.instance.flags = flags;
    t.instance.hole = hole;
    if (!s.ps) {
        uint32_t op = s.tss[0][gpu::kTssColorOp];
        t.instance.bright = op == kModulate2x ? 2.0f : op == kModulate4x ? 4.0f : 1.0f;
    }
    if (s.vs_handle & 1) t.instance.bright = kUnlit;
    g_drawing = &t;
    g_changed = true;
}

void Drawn(gpu::RenderContext& context, const gpu::State& s) {
    if (!g_drawing) return;
    Thing& t = *g_drawing;
    g_drawing = nullptr;
    for (int i = 0; i < 4; i++) {
        gpu::TextureDesc d;
        if (!s.textures[size_t(i)] || !gpu::DescribeStage(s, i, d)) continue;
        auto* texture = static_cast<ID3D12Resource*>(context.NativeTexture(i));
        // the only targets that things of the city are drawn with are the pictures cars reflect
        if (!texture) {
            if (d.format == 0x06 && d.width == d.height) t.instance.flags |= rays::kReflects;
            continue;
        }
        if (d.cube || d.depth > 1 || !(t.instance.flags & rays::kNoTexture)) continue;
        t.texture = texture;
        t.instance.texture = texture;
        t.instance.flags &= ~uint32_t(rays::kNoTexture);
    }
    if (t.instance.flags & rays::kReflects) {
        t.instance.flags &= ~uint32_t(rays::kSeeThrough);
        if (s.vs_handle & 1) t.instance.bright = kPaint;
    }
}

void End() {
    g_camera.reset();
    g_drawing = nullptr;
}

void Reset(gpu::RenderContext& context) {
    End();
    g_things.clear();
    g_passes.Stop();
    g_world.Stop();
    g_started = false;
    rays::Native native = Native(context);
    ray_tracing::g_available = native && rays::Available(native.device.Get());
}

const Eye* View() { return g_camera ? &g_eye : nullptr; }

bool Run(gpu::RenderContext& context, const Pass& pass) {
    rays::Native native = Native(context);
    if (!g_camera || !native) return false;
    if (g_changed) {
        static std::vector<rays::Instance> instances;
        instances.clear();
        Collect(instances);
        bool built = g_world.Build(native.list.Get(), instances, g_addresses);
        g_changed = !built;
        if (!built) {
            context.NativeDone();
            return false;
        }
    }
    auto resource = [&](gpu::Picture* p, bool write) {
        return p ? static_cast<ID3D12Resource*>(context.NativePicture(*p, write)) : nullptr;
    };
    rays::Pass p{.hlsl = pass.hlsl,
                 .ps = pass.ps,
                 .out = resource(pass.out, true),
                 .constants = pass.constants,
                 .bytes = pass.bytes,
                 .extra = pass.extra,
                 .extra_bytes = pass.extra_bytes};
    for (int i = 0; i < 4; i++) {
        p.in[i] = resource(pass.in[i], false);
        p.rect[i] = pass.rect[i];
    }
    bool ok = g_passes.Run(native.list.Get(), g_world, g_addresses, p);
    context.NativeDone();
    return ok;
}

}  // namespace ray_scene
