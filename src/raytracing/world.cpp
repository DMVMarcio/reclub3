#include "raytracing/world.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "core/log.h"
#include "raytracing/pool.h"

namespace rays {

namespace {

constexpr uint64_t kMiB = 1ull << 20;
constexpr Budget kBudget{.geometry = 48 * kMiB, .shapes = 96 * kMiB, .scratch = 16 * kMiB, .instances = 16384};
constexpr uint64_t kMeshUploadBytes = 8 * kMiB;  // the meshes' share of what goes to the card in a frame
constexpr uint64_t kForgotten = 900;             // frames unused
constexpr uint64_t kShapeAlign = 256;
constexpr uint64_t kGeometryAlign = 16;

uint64_t Align(uint64_t n, uint64_t to) { return (n + to - 1) & ~(to - 1); }

// as RAY_HLSL reads it
struct Record {
    uint32_t vertices, triangles, texture, flags;
    float bright, hole;
    uint32_t unused[2];
};

struct Mesh {
    MeshPlace place;
    uint64_t geometry_bytes, shape_at, shape_bytes, shape;
    uint64_t used;
    bool passing;  // of one frame only
};

struct Slotted {
    Texture texture;
    uint32_t slot;
    uint64_t used;
};

}  // namespace

struct World::Parts {
    Card* card = nullptr;
    uint64_t frame = 0;
    uint64_t sent = 0, mesh_bytes = 0, scratch_used = 0;  // of this frame's budgets
    Pool geometry_pool, shape_pool;
    std::unordered_map<uint64_t, Mesh> meshes;
    std::unordered_map<void*, Slotted> textures;
    std::vector<uint32_t> free_slots;
    std::vector<Copy> copies;
    std::vector<ShapeBuild> builds;
    std::vector<uint64_t> added;  // the meshes of those builds

    void Drop(const Mesh& m, uint64_t read_until) {
        card->DropShape(m.shape);
        geometry_pool.Give(m.place.at, m.geometry_bytes, read_until);
        shape_pool.Give(m.shape_at, m.shape_bytes, read_until);
    }

    void Forget(uint64_t older_than) {
        std::erase_if(meshes, [&](const auto& entry) {
            const Mesh& m = entry.second;
            if (m.used >= (m.passing ? frame - std::min<uint64_t>(frame, 1) : older_than)) return false;
            Drop(m, m.used);
            return true;
        });
        std::erase_if(textures, [&](const auto& t) {
            // its slot may still be read as well
            if (t.second.used >= std::min(older_than, frame - std::min(frame, kInFlight))) return false;
            free_slots.push_back(t.second.slot);
            return true;
        });
    }

    uint32_t Slot(const Texture& texture) {
        auto it = textures.find(texture.get());
        if (it == textures.end()) {
            if (free_slots.empty()) return UINT32_MAX;
            const uint32_t slot = free_slots.back();
            free_slots.pop_back();
            card->SetTexture(slot, texture.get());
            it = textures.emplace(texture.get(), Slotted{texture, slot, frame}).first;
        }
        it->second.used = frame;
        return it->second.slot;
    }
};

World::World() : parts_(std::make_unique<Parts>()) {}
World::~World() = default;

bool World::Start(Card& card) {
    Stop();
    if (!card.Start(kBudget)) {
        LOGW("rays: no memory on the graphics card for it");
        return false;
    }
    Parts& p = *parts_;
    p.card = &card;
    p.geometry_pool.Clear(kBudget.geometry);
    p.shape_pool.Clear(kBudget.shapes);
    for (uint32_t i = kTextureSlots; i-- > 0;) p.free_slots.push_back(i);
    return true;
}

void World::Stop() { parts_ = std::make_unique<Parts>(); }

void World::NewFrame(uint64_t frame) {
    Parts& p = *parts_;
    if (p.frame == frame) return;
    p.frame = frame;
    p.card->NewFrame(frame);
    p.sent = p.mesh_bytes = p.scratch_used = 0;
    // what was added and never built was never used either
    for (uint64_t key : p.added) {
        p.Drop(p.meshes.at(key), 0);
        p.meshes.erase(key);
    }
    p.added.clear();
    p.builds.clear();
    p.copies.clear();
    p.Forget(frame - std::min(frame, kForgotten));
    p.geometry_pool.Collect(frame - std::min(frame, kInFlight));
    p.shape_pool.Collect(frame - std::min(frame, kInFlight));
}

bool World::Has(uint64_t mesh) const { return parts_->meshes.contains(mesh); }

void World::Keep(uint64_t mesh) {
    auto it = parts_->meshes.find(mesh);
    if (it != parts_->meshes.end()) it->second.used = parts_->frame;
}

bool World::Room() const {
    const Parts& p = *parts_;
    return p.mesh_bytes < kMeshUploadBytes && p.scratch_used < kBudget.scratch * 3 / 4;
}

void World::Add(uint64_t key, std::span<const Vertex> vertices, std::span<const uint32_t> triangles, bool passing) {
    Parts& p = *parts_;
    Mesh m{};
    m.place.vertex_count = uint32_t(vertices.size());
    m.place.index_count = uint32_t(triangles.size());
    m.used = p.frame;
    m.passing = passing;
    m.geometry_bytes = Align(vertices.size_bytes() + triangles.size_bytes(), kGeometryAlign);
    const Card::Size size = p.card->SizeOf(m.place.vertex_count, m.place.index_count);
    m.shape_bytes = Align(size.shape, kShapeAlign);
    const uint64_t scratch = Align(size.scratch, kShapeAlign);
    if (!size.shape || p.scratch_used + scratch > kBudget.scratch) return;

    Sent sent;
    auto geometry = p.geometry_pool.Take(m.geometry_bytes);
    auto shape = p.shape_pool.Take(m.shape_bytes);
    auto* to = geometry && shape ? static_cast<uint8_t*>(Upload(m.geometry_bytes, sent)) : nullptr;
    if (to) m.shape = p.card->MakeShape(*shape, m.shape_bytes);
    if (!m.shape) {
        // full: what has not been seen for a while makes room, for a later frame
        if (geometry) p.geometry_pool.Give(*geometry, m.geometry_bytes, 0);
        if (shape) p.shape_pool.Give(*shape, m.shape_bytes, 0);
        p.Forget(p.frame - std::min(p.frame, uint64_t(60)));
        p.mesh_bytes = kMeshUploadBytes;
        return;
    }
    m.place.at = *geometry;
    m.shape_at = *shape;
    std::memcpy(to, vertices.data(), vertices.size_bytes());
    std::memcpy(to + vertices.size_bytes(), triangles.data(), triangles.size_bytes());
    p.copies.push_back({sent.at, m.place.at, m.geometry_bytes});
    p.builds.push_back({m.place, m.shape, m.shape_at, p.scratch_used});
    p.added.push_back(key);
    p.scratch_used += scratch;
    p.mesh_bytes += m.geometry_bytes;
    p.meshes.emplace(key, m);
}

bool World::Build(std::span<const Instance> instances, Sent& out) {
    Parts& p = *parts_;
    const size_t most = std::min<size_t>(instances.size(), kBudget.instances);
    Sent placed_at;
    auto* placed = static_cast<Placed*>(Upload(most * sizeof(Placed), placed_at));
    auto* records = static_cast<Record*>(Upload(most * sizeof(Record), out));
    if (!most || !placed || !records) return false;
    if (!p.builds.empty()) p.card->BuildShapes(p.copies, p.builds);
    p.copies.clear();
    p.builds.clear();
    p.added.clear();
    p.scratch_used = 0;

    uint32_t n = 0;
    for (const Instance& i : instances.first(most)) {
        auto it = p.meshes.find(i.mesh);
        if (it == p.meshes.end()) continue;
        Mesh& m = it->second;
        m.used = p.frame;
        uint32_t slot = i.texture && *i.texture ? p.Slot(*i.texture) : UINT32_MAX;
        uint32_t flags = i.flags | (slot == UINT32_MAX ? uint32_t(kNoTexture) : 0);
        if (flags & kNoTexture) slot = 0, flags &= ~uint32_t(kSeeThrough);
        records[n] = {uint32_t(m.place.at),
                      uint32_t(m.place.at + uint64_t(m.place.vertex_count) * sizeof(Vertex)),
                      slot,
                      flags,
                      i.bright,
                      i.hole,
                      {}};
        Placed d{};
        std::memcpy(d.rows, i.world, sizeof(d.rows));
        d.id_mask = n | 0xFFu << 24;
        d.unused_flags = flags & kSeeThrough ? Placed::kAsks : Placed::kOpaque;
        d.shape_address = m.shape;
        std::memcpy(&placed[n], &d, sizeof(d));
        n++;
    }
    if (!n) return false;
    p.card->BuildWorld(placed_at.at, n);
    return true;
}

void* World::Upload(uint64_t bytes, Sent& sent) {
    Parts& p = *parts_;
    const uint64_t at = Align(p.sent, kUploadAlign);
    uint8_t* to = p.card ? p.card->Upload() : nullptr;
    if (!to || at + bytes > kUploadBytes) return nullptr;
    p.sent = at + bytes;
    sent = {at, bytes};
    return to + at;
}

}  // namespace rays
