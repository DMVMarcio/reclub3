#include "modding/solids.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>

namespace modding {

struct Mesh {
    struct Box {
        Vec3 low, high;
        uint32_t first = 0, count = 0;  // its triangles or, with none, the first of its two boxes
    };
    std::vector<std::array<Vec3, 3>> triangles;
    std::vector<Box> boxes;
};

namespace {

constexpr uint32_t kLeaf = 4;  // triangles in the smallest boxes

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }

// An object's solid part where it stands
struct Placed {
    const Object* object;
    Vec3 axes[3], middle, half;
    float reach;  // of all of it, from its middle

    Vec3 Into(const Vec3& v) const {  // the model's own metres
        Vec3 out;
        const Vec3 from = v - object->place;
        for (size_t i = 0; i < 3; i++) out[i] = Dot(from, axes[i]) / Size(i);
        return out;
    }
    Vec3 OutOf(const Vec3& v) const {
        return object->place + axes[0] * (v[0] * Size(0)) + axes[1] * (v[1] * Size(1)) + axes[2] * (v[2] * Size(2));
    }
    float Size(size_t i) const { return std::abs(object->size[i]) < 1e-5f ? 1e-5f : object->size[i]; }
};

Placed PlacedAs(const Object& o) {
    Placed p{.object = &o};
    const auto axes = o.Axes();
    for (size_t i = 0; i < 3; i++) {
        p.axes[i] = axes[i];
        p.half[i] = std::abs((o.solid.high[i] - o.solid.low[i]) * 0.5f * o.size[i]);
    }
    p.middle = p.OutOf((o.solid.low + o.solid.high) * 0.5f);
    p.reach = Length(p.half);
    return p;
}

std::vector<Placed> g_placed;

void Grow(Mesh::Box& box, const Vec3& v) {
    for (size_t i = 0; i < 3; i++) box.low[i] = std::min(box.low[i], v[i]), box.high[i] = std::max(box.high[i], v[i]);
}

std::shared_ptr<const Mesh> Make(const model::Model& model) {
    auto mesh = std::make_shared<Mesh>();
    const std::vector<model::Matrix> nodes = model::Pose(model, {}, {}, 0);
    std::vector<std::array<Vec3, 3>> loose;
    std::vector<model::Vertex> bent;
    for (const model::Part& part : model.parts) {
        std::vector<Vec3> places;
        if (part.holds.empty()) {
            for (const model::Vertex& v : part.vertices)
                places.push_back(part.node < 0 ? v.place : model::Apply(nodes[size_t(part.node)], v.place));
        } else {
            model::Bend(model, part, nodes, bent);
            for (const model::Vertex& v : bent) places.push_back(v.place);
        }
        for (size_t i = 0; i + 2 < part.indices.size(); i += 3)
            loose.push_back({places[part.indices[i]], places[part.indices[i + 1]], places[part.indices[i + 2]]});
    }
    if (loose.empty()) return mesh;

    std::vector<uint32_t> order(loose.size());
    std::iota(order.begin(), order.end(), 0u);
    const auto middle = [&](uint32_t t, size_t axis) {
        return loose[t][0][axis] + loose[t][1][axis] + loose[t][2][axis];
    };
    mesh->boxes.push_back({.first = 0, .count = uint32_t(order.size())});
    for (size_t at = 0; at < mesh->boxes.size(); at++) {
        Mesh::Box box = mesh->boxes[at];
        box.low = {1e30f, 1e30f, 1e30f}, box.high = {-1e30f, -1e30f, -1e30f};
        for (uint32_t i = box.first; i < box.first + box.count; i++)
            for (const Vec3& v : loose[order[i]]) Grow(box, v);
        if (box.count > kLeaf) {
            const Vec3 size = box.high - box.low;
            const size_t axis = size_t(std::ranges::max_element(size) - size.begin());
            const auto begin = order.begin() + box.first;
            const uint32_t half = box.count / 2;
            std::nth_element(begin, begin + half, begin + box.count,
                             [&](uint32_t a, uint32_t b) { return middle(a, axis) < middle(b, axis); });
            const uint32_t first = box.first, count = box.count;
            box.first = uint32_t(mesh->boxes.size()), box.count = 0;
            mesh->boxes.push_back({.first = first, .count = half});
            mesh->boxes.push_back({.first = first + half, .count = count - half});
        }
        mesh->boxes[at] = box;
    }
    for (uint32_t t : order) mesh->triangles.push_back(loose[t]);
    return mesh;
}

// calls f with each triangle in the boxes that `inside` takes
template <class Inside, class F>
void Each(const Mesh& mesh, const Inside& inside, const F& f) {
    if (mesh.boxes.empty()) return;
    uint32_t waiting[64] = {0};
    for (size_t count = 1; count;) {
        const Mesh::Box& box = mesh.boxes[waiting[--count]];
        if (!inside(box)) continue;
        for (uint32_t i = box.first; i < box.first + box.count; i++) f(mesh.triangles[i]);
        if (!box.count && count + 2 <= std::size(waiting))
            waiting[count++] = box.first, waiting[count++] = box.first + 1;
    }
}

float MeetsMesh(const Placed& p, const Mesh& mesh, const Vec3& from, const Vec3& to, Vec3& normal) {
    const Vec3 a = p.Into(from), way = p.Into(to) - a;
    float first = 2;
    Vec3 found{};
    const auto inside = [&](const Mesh::Box& box) {
        float enters = 0, leaves = std::min(first, 1.0f);
        for (size_t i = 0; i < 3; i++) {
            if (std::abs(way[i]) < 1e-9f) {
                if (a[i] < box.low[i] || a[i] > box.high[i]) return false;
                continue;
            }
            const float x = (box.low[i] - a[i]) / way[i], y = (box.high[i] - a[i]) / way[i];
            enters = std::max(enters, std::min(x, y)), leaves = std::min(leaves, std::max(x, y));
        }
        return enters <= leaves + 1e-5f;
    };
    Each(mesh, inside, [&](const std::array<Vec3, 3>& t) {
        const Vec3 u = t[1] - t[0], v = t[2] - t[0], h = Cross(way, v);
        const float d = Dot(u, h);
        if (std::abs(d) < 1e-12f) return;
        const Vec3 s = a - t[0], q = Cross(s, u);
        const float x = Dot(s, h) / d, y = Dot(way, q) / d, share = Dot(v, q) / d;
        if (x < -1e-5f || y < -1e-5f || x + y > 1.00002f || share < 0 || share > 1 || share >= first) return;
        first = share;
        found = Cross(u, v);
    });
    if (first > 1) return 2;
    normal = {};
    for (size_t i = 0; i < 3; i++) normal = normal + p.axes[i] * (found[i] / p.Size(i));
    const float length = Length(normal);
    normal = normal * ((Dot(normal, to - from) > 0 ? -1 : 1) / std::max(length, 1e-20f));
    return first;
}

Vec3 Nearest(const std::array<Vec3, 3>& t, const Vec3& p) {
    const Vec3 u = t[1] - t[0], v = t[2] - t[0], n = Cross(u, v);
    const float area = Dot(n, n);
    if (area > 1e-16f) {
        const Vec3 w = p - t[0];
        const float y = Dot(Cross(u, w), n) / area, x = Dot(Cross(w, v), n) / area;
        if (x >= 0 && y >= 0 && x + y <= 1) return t[0] + u * x + v * y;
    }
    Vec3 best{};
    float least = 1e30f;
    for (size_t i = 0; i < 3; i++) {
        const Vec3 side = t[(i + 1) % 3] - t[i];
        const Vec3 at = t[i] + side * std::clamp(Dot(p - t[i], side) / std::max(Dot(side, side), 1e-12f), 0.0f, 1.0f);
        if (const float far = Dot(p - at, p - at); far < least) least = far, best = at;
    }
    return best;
}

bool Counts(const Above* above, const Vec3& at, const Vec3& out) {
    constexpr float kSlope = 0.6f;  // of the way up that a face looks
    return !above || Dot(at - above->place, above->up) >= (Dot(out, above->up) > kSlope ? above->slope : above->least);
}

Touch TouchesMesh(const Placed& p, const Mesh& mesh, const Vec3& place, float radius, const Above* above) {
    const Vec3 a = p.Into(place);
    Vec3 around;
    for (size_t i = 0; i < 3; i++) around[i] = radius / std::abs(p.Size(i));
    float least = radius;
    Touch out;
    const auto inside = [&](const Mesh::Box& box) {
        for (size_t i = 0; i < 3; i++)
            if (a[i] + around[i] < box.low[i] || a[i] - around[i] > box.high[i]) return false;
        return true;
    };
    Each(mesh, inside, [&](const std::array<Vec3, 3>& t) {
        const Vec3 at = Nearest({p.OutOf(t[0]), p.OutOf(t[1]), p.OutOf(t[2])}, place), off = place - at;
        const float far = Length(off);
        if (far >= least || far < 1e-5f || !Counts(above, at, off * (1 / far))) return;
        least = far;
        out = {radius - far, off * (1 / far), at};
    });
    return out;
}

float MeetsPlaced(const Placed& p, const Vec3& from, const Vec3& to, Vec3& normal) {
    const Vec3 start = from - p.middle, way = to - from;
    const float along = std::clamp(-Dot(start, way) / std::max(Dot(way, way), 1e-12f), 0.0f, 1.0f);
    const Vec3 nearest = start + way * along;
    if (Dot(nearest, nearest) > p.reach * p.reach * 1.01f + 0.01f) return 2;
    if (p.object->solid.shape == Solid::kMesh)
        return p.object->solid.mesh ? MeetsMesh(p, *p.object->solid.mesh, from, to, normal) : 2;
    float enters = -1, leaves = 1;
    for (size_t i = 0; i < 3; i++) {
        const float at = Dot(start, p.axes[i]), goes = Dot(way, p.axes[i]);
        if (std::abs(goes) < 1e-8f) {
            if (std::abs(at) > p.half[i]) return 2;
            continue;
        }
        float a = (-p.half[i] - at) / goes, b = (p.half[i] - at) / goes;
        if (a > b) std::swap(a, b);
        if (a > enters) enters = a, normal = p.axes[i] * (goes > 0 ? -1.0f : 1.0f);
        leaves = std::min(leaves, b);
    }
    return enters >= 0 && enters <= leaves ? enters : 2;
}

}  // namespace

std::shared_ptr<const Mesh> MeshOf(const std::shared_ptr<const model::Model>& model) {
    struct Known {
        std::weak_ptr<const model::Model> model;
        std::weak_ptr<const Mesh> mesh;
    };
    static std::map<const model::Model*, Known> known;
    Known& k = known[model.get()];
    if (k.model.lock() == model)
        if (auto mesh = k.mesh.lock()) return mesh;
    auto mesh = Make(*model);
    k = {model, mesh};
    return mesh;
}

Touch Touches(const Object& o, const Vec3& place, float radius, const Above* above) {
    if (o.solid.shape == Solid::kNone) return {};
    const Placed p = PlacedAs(o);
    const Vec3 to = place - p.middle;
    if (Dot(to, to) > (p.reach + radius) * (p.reach + radius)) return {};
    if (o.solid.shape == Solid::kMesh)
        return o.solid.mesh ? TouchesMesh(p, *o.solid.mesh, place, radius, above) : Touch{};
    Vec3 at{Dot(to, p.axes[0]), Dot(to, p.axes[1]), Dot(to, p.axes[2])}, near = at;
    float thick = radius;
    if (o.solid.shape == Solid::kRound) {
        const float round = std::max(p.half[0], p.half[2]), rest = std::max(p.half[1] - round, 0.0f);
        near = {0, std::clamp(at[1], -rest, rest), 0};
        thick += round;
    } else {
        for (size_t i = 0; i < 3; i++) near[i] = std::clamp(at[i], -p.half[i], p.half[i]);
    }
    const Vec3 off = at - near;
    const float far = Length(off);
    Vec3 out{};
    float depth;
    if (far > 1e-4f) {
        depth = thick - far;
        out = off * (1 / far);
    } else {  // its middle is inside: by the nearest side, but not down into the road
        size_t side = 0;
        float least = 1e9f;
        for (size_t i = 0; i < 3; i++)
            if (const float room = p.half[i] - std::abs(at[i]); i != 1 && room < least) least = room, side = i;
        depth = least + radius;
        out[side] = at[side] < 0 ? -1.0f : 1.0f;
    }
    if (depth <= 0) return {};
    const Vec3 way = p.axes[0] * out[0] + p.axes[1] * out[1] + p.axes[2] * out[2];
    const Touch touch{depth, way, place + way * (depth - radius)};
    return Counts(above, touch.at, way) ? touch : Touch{};
}

float Meets(const Object& o, const Vec3& from, const Vec3& to, Vec3& normal) {
    return o.solid.shape == Solid::kNone ? 2 : MeetsPlaced(PlacedAs(o), from, to, normal);
}

Found FirstMet(const Vec3& from, const Vec3& to) {
    Found out;
    for (const Placed& p : g_placed) {
        Vec3 normal;
        if (const float share = MeetsPlaced(p, from, to, normal); share < out.share) out = {share, normal, p.object};
    }
    return out;
}

void Settle() {
    g_placed.clear();
    for (const Object& o : All())
        if (o.solid.shape != Solid::kNone) g_placed.push_back(PlacedAs(o));
}

void ForgetSolid(const Object& object) {
    std::erase_if(g_placed, [&](const Placed& p) { return p.object == &object; });
}

}  // namespace modding
