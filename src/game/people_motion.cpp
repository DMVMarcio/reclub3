// A person is some twenty parts between joints. What a pixel of theirs shows belongs to the part it is nearest to, and
// was where that one's bone had it.
#include "game/people_motion.h"

#include <algorithm>
#include <cstring>
#include <map>

#include "game/city_parts.h"
#include "game/motion.h"
#include "game/ragdoll.h"

using city_parts::Read;
using ragdoll::kParents;
using scene::Camera;
using scene::Dot;
using scene::Vec3;
using scene::operator+;
using scene::operator-;

namespace {

constexpr size_t kBones = ragdoll::kBones;
constexpr uint32_t kMatrixSize = 0x30;
constexpr size_t kMostPeople = 32;
constexpr float kSeen = 60;      // metres: from there on they are a few pixels
constexpr float kFarJump = 3;    // metres in a frame: put somewhere else
constexpr float kReach = 0.35f;  // of clothes and hair from the joints
static_assert(people_motion::Limbs::kMost >= kBones);

// metres from the line between a joint and the one that carries it
constexpr float Thick(size_t bone) {
    using namespace ragdoll;
    switch (bone) {
        case kHead:
            return 0.3f;
        case kElbowL:
        case kElbowR:
        case kWristL:
        case kWristR:
        case kIndexL:
        case kIndexR:
            return 0.14f;
        case kKneeL:
        case kKneeR:
            return 0.2f;
        case kAnkleL:
        case kAnkleR:
            return 0.17f;
        default:
            return 0.28f;
    }
}

struct Bones {
    std::array<std::array<Vec3, 3>, kBones> axes;
    std::array<Vec3, kBones> places;
    float ground;
};
std::map<uint32_t, Bones> g_posed;                // since the last view ended
std::map<int, std::map<uint32_t, Bones>> g_last;  // by view

const char* const kHlsl = VIEW_HLSL(R"(
    float2 jitter; float2 slopes;
    float4 seen_to_world[3];
    float4 low; float4 high_; float4 ground;
    float4 ends[44]; float4 moves[66];
)") R"(
float2 move(float4 p : SV_Position) : SV_Target {
    float2 at = p.xy - jitter;
    float3 seen = float3((at - middle) / scale * float2(wide, high), -1) * Ahead(p.xy);
    // the road under them stays the city's
    if (dot(ground.xyz, seen) < ground.w + 0.02) discard;
    float best = 1;
    int part = -1;
    for (int i = 0; i < 22; i++) {
        float4 a = ends[i * 2];
        float3 along = ends[i * 2 + 1].xyz - a.xyz, to = seen - a.xyz;
        float far = length(to - along * saturate(dot(to, along) / max(dot(along, along), 1e-6))) / a.w;
        if (far < best) best = far, part = i;
    }
    if (part < 0) discard;
    float4 here = float4(seen, 1);
    float3 was = float3(dot(moves[part * 3], here), dot(moves[part * 3 + 1], here), dot(moves[part * 3 + 2], here));
    if (was.z > -0.05) return 0;
    return middle + was.xy / -was.z / slopes * scale - at;
}
)";

struct Constants {
    view::View view;
    float jitter[2], slopes[2];
    float seen[3][4];
    people_motion::Limbs limbs;
};
static_assert(sizeof(Constants) <= gpu::kPassBytes);

}  // namespace

namespace people_motion {

void Posed(uint32_t person, uint32_t matrices, uint32_t count, float ground) {
    if (count != kBones) return;
    Bones& bones = g_posed[person];
    for (uint32_t i = 0; i < kBones; i++) {
        const uint32_t at = matrices + i * kMatrixSize;
        bones.axes[i] = {Read(at), Read(at + 12), Read(at + 24)};
        bones.places[i] = Read(at + 36);
    }
    bones.ground = ground;
}

std::vector<Limbs> Of(const Camera& now, const Camera& before, int where) {
    std::map<uint32_t, Bones> posed = std::move(g_posed);
    g_posed.clear();
    std::map<uint32_t, Bones>& last = g_last[where];
    std::vector<std::pair<float, uint32_t>> near;
    for (const auto& [person, bones] : posed) {
        const auto was = last.find(person);
        if (was == last.end()) continue;
        const Vec3 to = bones.places[0] - now.place, went = bones.places[0] - was->second.places[0];
        if (Dot(to, to) < kSeen * kSeen && Dot(went, went) < kFarJump * kFarJump) near.push_back({Dot(to, to), person});
    }
    std::ranges::sort(near);
    if (near.size() > kMostPeople) near.resize(kMostPeople);

    const std::array<Vec3, 3> seen{now.right, now.up, now.back}, seen_before{before.right, before.up, before.back};
    auto put = [&](float out[4], const Vec3& world, float fourth) {
        const Vec3 to = world - now.place;
        for (size_t i = 0; i < 3; i++) out[i] = Dot(seen[i], to);
        out[3] = fourth;
    };
    std::vector<Limbs> out;
    for (const auto& [_, person] : near) {
        const Bones &is = posed.at(person), &was = last.at(person);
        Limbs limbs{};
        for (size_t c = 0; c < 3; c++) {
            limbs.low[c] = 1e9f, limbs.high[c] = -1e9f;
            limbs.ground[c] = seen[c][1];
            for (const Vec3& place : is.places) {
                limbs.low[c] = std::min(limbs.low[c], place[c] - now.place[c] - kReach);
                limbs.high[c] = std::max(limbs.high[c], place[c] - now.place[c] + kReach);
            }
        }
        limbs.ground[3] = is.ground - now.place[1];
        for (size_t i = 0; i < kBones; i++) {
            // a part goes with the bone at its beginning; a hand, a foot and the head with their own
            const bool ends = i == ragdoll::kHead || i == ragdoll::kIndexL || i == ragdoll::kIndexR ||
                              i == ragdoll::kAnkleL || i == ragdoll::kAnkleR;
            const size_t from = kParents[i], by = ends ? i : from;
            put(limbs.ends[i][0], is.places[from], Thick(i));
            put(limbs.ends[i][1], is.places[i], 0);
            // before = seen_before * was.axes^T * is.axes * seen^T, of rows
            for (size_t r = 0; r < 3; r++) {
                Vec3 along{};  // the camera's axis of before, in the bone's own and then in the world of now
                for (size_t k = 0; k < 3; k++) {
                    const float share = Dot(seen_before[r], was.axes[by][k]);
                    for (size_t c = 0; c < 3; c++) along[c] += share * is.axes[by][k][c];
                }
                for (size_t c = 0; c < 3; c++) limbs.moves[i][r][c] = Dot(along, seen[c]);
                limbs.moves[i][r][3] =
                    Dot(along, now.place - is.places[by]) + Dot(seen_before[r], was.places[by] - before.place);
            }
        }
        out.push_back(limbs);
    }
    last = std::move(posed);
    return out;
}

bool Draw(gpu::RenderContext& context, gpu::Picture& depth, const view::View& fitted, const float jitter[2],
          const float slopes[2], const float seen[3][4], const Limbs* people, size_t count, gpu::Picture& out) {
    Constants c{.view = fitted, .jitter = {jitter[0], jitter[1]}, .slopes = {slopes[0], slopes[1]}};
    std::memcpy(c.seen, seen, sizeof(c.seen));
    gpu::PassInfo pass{.hlsl = kHlsl, .ps = "move", .in = {&depth}, .constants = &c, .bytes = sizeof(c)};
    for (size_t i = count; i-- > 0;) {  // the nearest last
        std::memcpy(&c.limbs, people + i, sizeof(c.limbs));
        if (!motion::Bounds(fitted, seen, c.limbs.low, c.limbs.high, out, pass.rect)) continue;
        if (!context.RunPass(pass, out)) return false;
    }
    return true;
}

}  // namespace people_motion
