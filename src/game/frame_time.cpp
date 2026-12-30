// Which part of the frame is under way, on the game's thread, the renderer's and the GPU. The game's thread says so with
// a command between its draws, only while the profiler is shown
#include "game/frame_time.h"

#include <algorithm>

#include "game/city_parts.h"
#include "game/scene.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;
using namespace frame_parts;

namespace {

constexpr uint32_t kMakeSpace = 0x416850;  // D3DDevice_MakeSpace: has the runtime read what the game wrote as commands
constexpr uint32_t kRoadPhase = 4, kCarPhase = 8;  // of the city: the pictures that the road and the cars reflect
constexpr uint32_t kSkyPart = 0;                   // of the city's 18, see city_parts.h
constexpr uint32_t kParticleLists = 0x4D6308;      // the particle systems
constexpr uint32_t kFirstSystem = 4, kListCount = 0x404;
constexpr uint32_t kPlainSystem = 0x44BAA4, kOtherSystem = 0x455ECC, kSystemCount = 0x14;  // vtables; u16
constexpr uint32_t kHeap = 0x52B488, kHeapUsed = 0x10;

Part g_part = kRest;          // the game's thread
int g_said = -1;              // the last one sent
uint8_t g_card = kRest;       // the renderer's thread: what the GPU is on
uint8_t g_card_game = kRest;  // the same, of the game's own draws

Part OfPhase(uint32_t phase) { return phase == kRoadPhase ? kRoadPicture : phase == kCarPhase ? kCarPicture : kCity; }

void MarkCard(gpu::RenderContext& context, uint8_t part) {
    if (part == g_card) return;
    g_card = part;
    context.Mark(part);
}

void CountGame() {
    // both are garbage while the game starts
    if (const uint32_t heap = R32(kHeap); city_parts::ValidStruct(heap))
        g_counts[kGameMemory] = R32(heap + kHeapUsed) >> 20;
    const uint32_t lists = R32(kParticleLists);
    if (!city_parts::ValidStruct(lists)) return;
    uint32_t all = 0;
    for (uint32_t i = 0; i < std::min(R32(lists + kListCount), 256u); i++) {
        const uint32_t system = R32(lists + kFirstSystem + i * 4);
        const uint32_t kind = city_parts::ValidStruct(system) ? R32(system) : 0;
        if (kind == kPlainSystem || kind == kOtherSystem) all += G<uint16_t>(system + kSystemCount);
    }
    g_counts[kGameParticles] = all;
}

}  // namespace

namespace frame_time {

void Turn(X86Context& ctx, Part part) {
    g_part = part;
    cost::Turn(cost::kTitle, part);
    if (!cost::g_on) {
        g_said = -1;
        return;
    }
    if (g_said == part) return;
    g_said = part;
    CallGuest(ctx, kMakeSpace, {});
    const float value = part;
    d3d::Post(scene::kPart, &value, 1);
}

During::During(X86Context& ctx, Part part) : ctx_(ctx), before_(g_part) { Turn(ctx, part); }
During::~During() { Turn(ctx_, before_); }

Pass::Pass(gpu::RenderContext& context, Part part) : context_(context), on_(part != kRest) {
    if (!on_) return;
    before_ = cost::Turn(cost::kRenderer, part);
    card_before_ = g_card;
    MarkCard(context, part);
}

Pass::~Pass() {
    if (!on_) return;
    cost::Turn(cost::kRenderer, before_);
    MarkCard(context_, card_before_);
}

void Turned(gpu::RenderContext& context, const float* values, uint32_t count) {
    if (count != 1) return;
    g_card_game = uint8_t(values[0]);
    cost::Turn(cost::kRenderer, g_card_game);
    g_card = 0xFF;  // the runtime marks the end of a frame by itself
    MarkCard(context, g_card_game);
}

void BeforeDraw(gpu::RenderContext& context, bool tree) {
    if (cost::g_on) MarkCard(context, tree ? uint8_t(kTrees) : g_card_game);
}

}  // namespace frame_time

// before a part of the city is drawn in a phase: ebp the phase's bit, edi the part's place in the list
void BeforeCityPart(X86Context& ctx, uint8_t*) {
    Part part = OfPhase(ctx.ebp);
    if (part == kCity) {
        if (ctx.edi == kSkyPart) part = kSky;
        if (ctx.edi == city_parts::kTraffic) part = kTraffic;
        if (ctx.edi == city_parts::kRaceCars) part = kCars;
    }
    frame_time::Turn(ctx, part);
}

// the whole city, thiscall()
X86_EXTERN_FUNC(__imp__sub_0009B360);
X86_FUNC(sub_0009B360) {
    frame_time::During city(ctx, kCity);
    __imp__sub_0009B360(ctx, base);
}

// a frame is drawn, menus and all, thiscall()
X86_EXTERN_FUNC(__imp__sub_0001F510);
X86_FUNC(sub_0001F510) {
    if (cost::g_on) CountGame();
    g_said = -1;
    frame_time::During display(ctx, kDisplay);
    __imp__sub_0001F510(ctx, base);
}

// what the game does without drawing: with a city, and in the menus, thiscall()
#define COUNT_AS(address, part)                \
    X86_EXTERN_FUNC(__imp__sub_##address);     \
    X86_FUNC(sub_##address) {                  \
        cost::Scope scope(cost::kTitle, part); \
        __imp__sub_##address(ctx, base);       \
    }
COUNT_AS(0001EDB0, kSimulation)
COUNT_AS(0001F400, kSimulation)
COUNT_AS(002224A0, kPeople)
COUNT_AS(00034340, kParticles)
