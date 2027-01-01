#include "game/ray_blocks.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "game/city_blocks.h"
#include "game/city_parts.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;
using scene::operator-;
using scene::Vec3;

namespace {

constexpr uint32_t kMakeSpace = 0x416850;          // D3DDevice_MakeSpace, stdcall()
constexpr uint32_t kSolidPhases[] = {2, 8, 0x40};  // the ground, what stands on it, and signs and railings
constexpr uint32_t kSolidProp = 0x4640B8, kLampPost = 0x464288;  // vtables
constexpr uint32_t kPropPlace = 0x48;

constexpr float kLeaves = 1.3f;     // times as far as it is taught, what is forgotten
constexpr uint32_t kAFrame = 8;     // things taught in one
constexpr uint32_t kLook = 10;      // frames from one look around to the next
constexpr uint32_t kTryAgain = 40;  // frames, when its textures or shaders were not there yet
constexpr uint32_t kMostTries = 12;

struct Block {
    uint32_t at;
    Vec3 place, middle;
    float around;
    uint32_t prop = 0;  // 1 for one
};
struct Known {
    Vec3 place;
    uint32_t asked = 0, tries = 0;
    bool known = false;
    bool near = true;
};

city_blocks::List g_list;
uint32_t g_first = 0;
std::vector<Block> g_blocks;  // of the list, with a shape
std::unordered_map<uint32_t, Known> g_known;
std::vector<Block> g_wanted;
uint32_t g_frame = 0;
bool g_teaching = false;

std::mutex g_lock;
std::vector<std::pair<uint32_t, bool>> g_answers;
std::atomic<bool> g_gone = false;

void Post(ray_blocks::Order::What what, const Block& b) {
    ray_blocks::Order o{.what = what, .block = b.at, .prop = b.prop};
    std::ranges::copy(b.place, o.place);
    std::ranges::copy(b.middle, o.middle);
    d3d::Post(scene::kRayBlock, reinterpret_cast<const float*>(&o), sizeof(o) / sizeof(float));
}

Block Read(uint32_t at) {
    const uint32_t model = R32(at + city_blocks::kModel);
    Block b{.at = at, .around = G<float>(model + city_blocks::kAround)};
    b.middle = city_parts::Read(model + city_blocks::kMiddle);
    b.place = b.middle;  // one in its place has a matrix that is only this
    if (!city_blocks::Placed(at)) return b;
    std::array<Vec3, 4> rows;
    for (uint32_t i = 0; i < 4; i++) rows[i] = city_parts::Read(at + city_blocks::kMatrix + i * 12);
    b.place = rows[3];
    const Vec3 own = b.middle;
    for (size_t i = 0; i < 3; i++)
        b.middle[i] = rows[0][i] * own[0] + rows[1][i] * own[1] + rows[2][i] * own[2] + rows[3][i];
    return b;
}

bool Near(const Block& b, const Vec3& from, float reach) {
    Vec3 to = b.middle - from;
    reach += b.around;
    return scene::Dot(to, to) < reach * reach;
}

void ForgetCity() {
    for (const auto& [at, known] : g_known) Post(ray_blocks::Order::kForget, {.at = at});
    g_known.clear();
    g_blocks.clear();
    g_wanted.clear();
}

// what of the city is near, once in a while: some of it may be new, moved or gone
void Look(const Vec3& from, float blocks, float props) {
    g_wanted.clear();
    for (auto& [at, known] : g_known) known.near = false;
    auto see = [&](const Block& b, float reach) {
        auto it = g_known.find(b.at);
        if (it != g_known.end() && it->second.place != b.place) {  // knocked over
            Post(ray_blocks::Order::kForget, b);
            g_known.erase(it);
            return;  // while it moves it is not taught
        }
        if (!Near(b, from, it == g_known.end() ? reach : reach * kLeaves)) return;
        Known& k = g_known.try_emplace(b.at, Known{.place = b.place}).first->second;
        k.near = true;
        if (!k.known && k.tries < kMostTries && (!k.tries || g_frame - k.asked >= kTryAgain)) g_wanted.push_back(b);
    };
    const city_blocks::List list = city_blocks::All();
    if (g_blocks.empty()) {
        for (uint32_t i = 0; i < list.Count(); i++) {
            const uint32_t at = list[i];
            if (city_blocks::Is(at) && city_blocks::Loaded(at)) g_blocks.push_back(Read(at));
        }
    }
    for (const Block& b : g_blocks) see(b, blocks);
    city_parts::ForEachProp([&](uint32_t prop) {
        if (R32(prop) != kSolidProp && R32(prop) != kLampPost) return;
        const Vec3 place = city_parts::Read(prop + kPropPlace);
        see({.at = prop, .place = place, .middle = place, .around = 0, .prop = 1}, props);
    });
    std::erase_if(g_known, [](const auto& k) {
        if (!k.second.near) Post(ray_blocks::Order::kForget, {.at = k.first});
        return !k.second.near;
    });
}

// Whether it is still what was seen: the game may have let go of it since the last look, as on the way to the garage,
// and given its memory to something else
bool Still(const Block& b) {
    if (city_blocks::Is(b.at)) return city_blocks::Loaded(b.at) && Read(b.at).place == b.place;
    const uint32_t kind = R32(b.at);
    return (kind == kSolidProp || kind == kLampPost) && city_parts::Read(b.at + kPropPlace) == b.place;
}

// drawn as it is from close by, whatever it was last drawn as
void Draw(X86Context& ctx, const Block& b) {
    const uint8_t detail = std::exchange(G<uint8_t>(b.at + city_blocks::kDetail), uint8_t(0));
    for (uint32_t phase : kSolidPhases) {
        ctx.ecx = b.at;
        CallGuest(ctx, R32(R32(b.at) + city_blocks::kDraw), {phase});
    }
    G<uint8_t>(b.at + city_blocks::kDetail) = detail;
}

}  // namespace

namespace ray_blocks {

void Teach(X86Context& ctx, const scene::Camera& camera, float blocks, float props) {
    const city_blocks::List list = city_blocks::All();
    const uint32_t first = list ? list[0] : 0;
    if (list != g_list || first != g_first) {
        ForgetCity();
        g_list = list;
        g_first = first;
    }
    if (g_gone.exchange(false)) ForgetCity();
    if (!list) return;
    {
        std::lock_guard lock(g_lock);
        for (auto [block, known] : g_answers) {
            auto it = g_known.find(block);
            if (it == g_known.end()) continue;
            if (!known && it->second.known) it->second.tries = 0;  // it was, and its memory went to others
            it->second.known = known;
        }
        g_answers.clear();
    }
    if (g_frame++ % kLook == 0) Look(camera.place, blocks, props);
    if (g_wanted.empty()) return;

    // some of the game's drawing is written as commands, which must come before and after ours in their order
    CallGuest(ctx, kMakeSpace, {});
    for (uint32_t i = 0; i < kAFrame && !g_wanted.empty(); i++) {
        const Block b = g_wanted.back();
        g_wanted.pop_back();
        auto it = g_known.find(b.at);
        if (it == g_known.end() || !Still(b)) continue;
        it->second.asked = g_frame;
        it->second.tries++;
        Post(Order::kLearn, b);
        g_teaching = true;
        Draw(ctx, b);
        g_teaching = false;
        CallGuest(ctx, kMakeSpace, {});
        Post(Order::kLearned, b);
    }
}

bool Teaching() { return g_teaching; }

void Answer(uint32_t block, bool known) {
    std::lock_guard lock(g_lock);
    g_answers.emplace_back(block, known);
}

void ForgetAll() { g_gone = true; }

}  // namespace ray_blocks
