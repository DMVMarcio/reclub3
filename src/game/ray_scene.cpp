#include "game/ray_scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/ray_tracing.h"
#include "game/frame_time.h"
#include "game/picture_holes.h"
#include "game/mod_objects.h"
#include "game/ray_blocks.h"
#include "game/ray_mesh.h"
#include "gpu/shaders.h"
#include "raytracing/pass.h"
#include "raytracing/world.h"
#include "xdk/d3d8.h"

using namespace scene;

namespace {

// D3DTRANSFORMSTATETYPE, and where cars and wheels have their matrix, already with the camera's: rows of x, y, z and w
constexpr size_t kWorld = 256, kProgramMatrix = 96 + 4;
// The city's light is in its textures and colours. That of cars and people is worked out as they are drawn: where the
// picture does not show them they are taken for things in the dark, and paint, whose colour comes from elsewhere, more so
constexpr float kUnlit = 0.25f, kPaint = 0.08f;
constexpr uint32_t kModulate2x = 5, kModulate4x = 6;

constexpr uint32_t kCameraFloats = sizeof(Camera) / sizeof(float);
constexpr uint64_t kKept = 600;     // frames a block out of the picture is kept
constexpr uint32_t kSettled = 30;   // frames drawn before that: a menu makes new shapes for each of its frames
constexpr float kKeptNear = 250;    // metres
constexpr uint64_t kLongAgo = 120;  // frames without a view: another place was loaded

struct Thing {
    rays::Instance instance;
    rays::Texture texture;
    uint64_t view;  // it was last drawn in
    uint64_t frame;
    uint32_t seen;  // frames drawn in
    bool stays;     // a block of the city, which never moves
    float middle[3];
    uint32_t picture;  // whose holes were looked for, and whether there are none
    bool whole;
};

// a block of the city that stays though it is out of the picture
struct Learned {
    Vec3 place;  // its matrix's, by which the game's own drawings of it are told
    std::vector<Thing> things;
};

std::unique_ptr<rays::Card> g_card;  // before what is made on it
rays::World g_world;
rays::Passes g_passes;
bool g_started = false;

std::unordered_map<uint64_t, Thing> g_things;
std::unordered_map<uint32_t, Learned> g_learned;
std::unordered_set<uint64_t> g_places;  // the cells of what the game drew in this view, and those with each shape
uint32_t g_learning = 0;                // the block being learned
uint32_t g_left = 0;                    // its draws that did not end
Thing* g_drawing = nullptr;             // of the draw going on; the map keeps its things in place
std::optional<Camera> g_camera;
ray_scene::Eye g_eye;
uint32_t g_target = 0;  // the view's picture
uint64_t g_view = 0, g_frame = 0;
bool g_changed = false;  // since the world was last built
rays::Sent g_records;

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

// Tyre marks, glows and bits of dust: squares painted over the picture, of new vertices in each frame. Kept as shapes
// they took all of the world's memory within a minute, and no building found room in it
bool Loose(const gpu::State& s, const gpu::Assembled& a, uint32_t flags) {
    constexpr uint32_t kPlaceColourTexture = 0x142;
    return s.vs_handle == kPlaceColourTexture && !a.index_count && (flags & rays::kSeeThrough);
}

// Of half a metre. Vertex programs are given a matrix with the camera's, and the place that is left of it is near enough
uint64_t Cell(const Vec3& place) {
    int64_t at[3];
    for (size_t i = 0; i < 3; i++) at[i] = int64_t(std::floor(place[i] * 2));
    return uint64_t(at[0] & 0x1FFFFF) << 42 | uint64_t(at[1] & 0x1FFFFF) << 21 | uint64_t(at[2] & 0x1FFFFF);
}

uint64_t Shaped(uint64_t cell, uint64_t mesh) { return gpu::Hash(&cell, sizeof(cell), mesh); }

// anything there, or only that shape
bool IsShown(const Vec3& place, uint64_t mesh = 0) {
    constexpr float kOff = 0.06f;
    for (int i = 0; i < 8; i++) {
        Vec3 at = place;
        for (size_t k = 0; k < 3; k++) at[k] += i >> k & 1 ? kOff : -kOff;
        const uint64_t cell = Cell(at);
        if (g_places.contains(mesh ? Shaped(cell, mesh) : cell)) return true;
    }
    return false;
}

// its memory is taken once an effect asks for it
bool Start() {
    if (g_started) return true;
    g_started = g_card && g_world.Start(*g_card);
    if (g_started) {
        g_passes.Start(*g_card);
    } else {
        ray_tracing::g_available = false;
    }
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
        out.back().texture = &t.texture;
        ++it;
    }
    // What the game draws itself is as detailed as it is seen, and leans in the wind: that goes first. A block may be a
    // whole quarter, of which it draws only what is in the picture: a square without the building beside it
    for (auto it = g_learned.begin(); it != g_learned.end();) {
        const Learned& l = it->second;
        if (std::ranges::any_of(l.things, [](const Thing& t) { return !g_world.Has(t.instance.mesh); })) {
            ray_blocks::Answer(it->first, false);
            it = g_learned.erase(it);
            continue;
        }
        const bool shown = IsShown(l.place);
        static std::vector<bool> drawn;
        drawn.assign(l.things.size(), false);
        bool alike = false;  // it is drawn with the shapes that were learned
        for (size_t i = 0; shown && i < l.things.size(); i++) {
            const rays::Instance& own = l.things[i].instance;
            drawn[i] = IsShown({own.world[3], own.world[7], own.world[11]}, own.mesh);
            alike = alike || drawn[i];
        }
        for (size_t i = 0; i < l.things.size(); i++) {
            const Thing& t = l.things[i];
            if (shown && (drawn[i] || !alike)) {
                g_world.Keep(t.instance.mesh);
            } else {
                out.push_back(t.instance);
                out.back().texture = &t.texture;
            }
        }
        ++it;
    }
}

void ForgetAll() {
    g_things.clear();
    g_learned.clear();
    g_learning = 0;
    ray_blocks::ForgetAll();
}

// the texture and the lamp it is drawn under
void Light(Thing& t, const gpu::State& s, uint32_t flags, float hole) {
    // a ray stops to read the picture of what may have holes, which most of the city is said to and does not
    if (flags & rays::kSeeThrough) {
        if (t.picture != s.textures[0]) {
            const picture_holes::Mask* mask = picture_holes::Of(s, hole);
            t.picture = s.textures[0];
            t.whole = mask && !picture_holes::Any(*mask);
        }
        if (t.whole) flags &= ~uint32_t(rays::kSeeThrough);
    }
    t.instance.flags = flags;
    t.instance.hole = hole;
    if (!s.ps) {
        uint32_t op = s.tss[0][gpu::kTssColorOp];
        t.instance.bright = op == kModulate2x ? 2.0f : op == kModulate4x ? 4.0f : 1.0f;
    }
    if (s.vs_handle & 1) t.instance.bright = kUnlit;
}

}  // namespace

namespace ray_scene {

void SendBegin(const Camera& camera) {
    d3d::Post(scene::kRaysBegin, reinterpret_cast<const float*>(&camera), kCameraFloats);
}

void Begin(gpu::RenderContext& context, const gpu::State& state, const float* values, uint32_t count) {
    g_camera.reset();
    g_drawing = nullptr;
    if (count != kCameraFloats || !ray_tracing::Any() || !Start()) return;
    uint64_t frame = context.Presents() + rays::kInFlight;
    if (frame > g_frame + kLongAgo) ForgetAll();
    g_frame = frame;
    g_world.NewFrame(frame);
    Camera c;
    std::memcpy(&c, values, sizeof(c));
    g_camera = c;
    g_target = state.rt.data;
    g_view++;
    g_places.clear();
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
    if (!ray_mesh::Solid(s, flags, hole)) return;
    if (!g_learning && Loose(s, a, flags)) return;
    ray_mesh::Bones bones = ray_mesh::FindBones(s, a);
    uint64_t mesh = ray_mesh::Key(a, bones);
    if (!mesh) return;
    rays::Instance instance{.mesh = mesh, .flags = flags, .bright = 1, .hole = hole};
    bool stays;
    Place(s, instance.world, stays);
    if (!g_learning) {
        const uint64_t cell = Cell({instance.world[3], instance.world[7], instance.world[11]});
        g_places.insert(cell);
        g_places.insert(Shaped(cell, mesh));
    }
    uint64_t key = gpu::Hash(instance.world, sizeof(instance.world), mesh);
    g_left += g_learning != 0;
    if (!g_world.Has(mesh)) {
        static ray_mesh::Mesh made;
        if (!g_world.Room()) return;
        if (!ray_mesh::Read(a, bones, made)) return;
        g_world.Add(mesh, made.vertices, made.triangles, bones != nullptr || mod_objects::Bends());
        if (!g_world.Has(mesh)) return;
    }
    if (g_learning) {
        std::vector<Thing>& things = g_learned[g_learning].things;
        g_drawing = &things.emplace_back(Thing{.instance = instance});
        Light(*g_drawing, s, flags, hole);
        if (s.vs_handle & 1) g_drawing->instance.bright = 1;  // it has its light in its colours, whatever draws it
        return;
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
    Light(t, s, flags, hole);
    g_drawing = &t;
    g_changed = true;
}

void Drawn(gpu::RenderContext& context, const gpu::State& s) {
    if (!g_drawing) return;
    Thing& t = *g_drawing;
    g_drawing = nullptr;
    if (g_learning) g_left--;
    for (int i = 0; i < 4; i++) {
        gpu::TextureDesc d;
        if (!s.textures[size_t(i)] || !gpu::DescribeStage(s, i, d)) continue;
        void* texture = context.NativeTexture(i);
        // the only targets that things of the city are drawn with are the pictures cars reflect
        if (!texture) {
            if (d.format == 0x06 && d.width == d.height) t.instance.flags |= rays::kReflects;
            continue;
        }
        if (d.cube || d.depth > 1 || !(t.instance.flags & rays::kNoTexture)) continue;
        if (t.texture.get() != texture) t.texture = context.KeepTexture(i);
        t.instance.flags &= ~uint32_t(rays::kNoTexture);
    }
    if (t.instance.flags & rays::kReflects) {
        t.instance.flags &= ~uint32_t(rays::kSeeThrough);
        if (s.vs_handle & 1) t.instance.bright = kPaint;
    }
}

void Learn(const float* values, uint32_t count) {
    ray_blocks::Order o;
    if (count != sizeof(o) / sizeof(float)) return;
    std::memcpy(&o, values, sizeof(o));
    if (o.what == ray_blocks::Order::kForget) {
        g_learned.erase(o.block);
    } else if (o.what == ray_blocks::Order::kLearn) {
        g_drawing = nullptr;
        g_left = 0;
        g_learning = g_camera ? o.block : 0;
        if (g_learning) g_learned[g_learning] = {.place = {o.place[0], o.place[1], o.place[2]}};
    } else {
        const bool known = std::exchange(g_learning, 0) && !g_left;
        if (!known) g_learned.erase(o.block);
        g_changed = true;
        ray_blocks::Answer(o.block, known);
    }
}

bool Learning() { return g_learning != 0; }

void End() {
    g_camera.reset();
    g_drawing = nullptr;
}

void Reset(gpu::RenderContext& context) {
    Stop();
    g_card = rays::MakeCard(context);
    ray_tracing::g_available = g_card != nullptr;
}

void Stop() {
    End();
    if (g_card) g_card->Finish();
    ForgetAll();
    g_passes.Stop();
    g_world.Stop();
    g_card.reset();
    g_started = false;
}

const Eye* View() { return g_camera ? &g_eye : nullptr; }

bool Run(gpu::RenderContext& context, const Pass& pass) {
    if (!g_camera || !g_card->Open(context)) return false;
    if (g_changed) {
        frame_time::Pass building(context, frame_parts::kRayScene);
        static std::vector<rays::Instance> instances;
        instances.clear();
        Collect(instances);
        frame_parts::g_counts[frame_parts::kRayThings] = uint32_t(instances.size());
        bool built = g_world.Build(instances, g_records);
        g_changed = !built;
        if (!built) {
            context.NativeDone();
            return false;
        }
    }
    rays::Pass p{.hlsl = pass.hlsl,
                 .ps = pass.ps,
                 .out = pass.out,
                 .constants = pass.constants,
                 .bytes = pass.bytes,
                 .extra = pass.extra,
                 .extra_bytes = pass.extra_bytes};
    for (int i = 0; i < 4; i++) {
        p.in[i] = pass.in[i];
        p.rect[i] = pass.rect[i];
    }
    bool ok = g_passes.Run(g_world, g_records, p);
    context.NativeDone();
    return ok;
}

}  // namespace ray_scene
