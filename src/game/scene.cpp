// Sends our passes over the city to the renderer, once a frame and view.
#include "game/scene.h"

#include <bit>

#include "common/ray_tracing.h"
#include "core/log.h"
#include "game/ambient_occlusion.h"
#include "game/bounced_light.h"
#include "game/car_paint.h"
#include "game/car_shadow.h"
#include "game/city_lights.h"
#include "game/city_shape.h"
#include "game/clouds.h"
#include "game/distance_fog.h"
#include "game/foliage.h"
#include "game/grass.h"
#include "game/light_beams.h"
#include "game/light_sources.h"
#include "game/lightning.h"
#include "game/litter_pass.h"
#include "game/low_mist.h"
#include "game/materials.h"
#include "game/night_sky.h"
#include "game/paint_map.h"
#include "game/puffs.h"
#include "game/rain.h"
#include "game/ray_blocks.h"
#include "game/ray_scene.h"
#include "game/scene_pass.h"
#include "game/sky_light.h"
#include "game/steam.h"
#include "game/street_air.h"
#include "game/sun_moon.h"
#include "game/sun_rays.h"
#include "game/wet_road.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// of the city's phases (0x92960): the first one after the ground's, and the one after the game's own shadows
constexpr uint32_t kCarPhase = 0x10, kLastPhase = 0x800;
constexpr uint32_t kMakeSpace = 0x416850;  // D3DDevice_MakeSpace, stdcall()

constexpr uint32_t kClear = 0x2D1850;  // cdecl(what, color, depth, stencil)
constexpr uint32_t kClearDepth = 3;    // and stencil

// the viewport in use: the projection and its own matrix, of rows. The camera's place it holds is that of the last time
// another took its turn, often a frame ago
constexpr uint32_t kCamera = 0x558BB4;
constexpr uint32_t kProjection = 0x4, kViewport = 0x44;
constexpr uint32_t kCameraWorld = 0x559860;  // the place of the camera drawn with now, rows of four
// The views made at the start of the frame, with the camera and what it sees, two for each player. A view's camera is
// drawn with only after the first clear: rows of three
constexpr uint32_t kViews = 0x510E1C, kFirstView = 0x1D8, kViewSize = 0x214;
constexpr uint32_t kCity = 0x50715C, kPlayerDrawn = 0x454;

scene::Vec3 Read(uint32_t va) { return {G<float>(va), G<float>(va + 4), G<float>(va + 8)}; }

scene::Camera ReadCamera(uint32_t world = kCameraWorld, uint32_t row = 16) {
    uint32_t va = R32(kCamera);
    if (!va || (va & 3u) || (va & ~0x80000000u) < 0x10000u) return {};
    uint32_t projection = va + kProjection, viewport = va + kViewport;
    return {.right = Read(world),
            .up = Read(world + row),
            .back = Read(world + row * 2),
            .place = Read(world + row * 3),
            .wide = 1 / G<float>(projection),
            .high = 1 / G<float>(projection + 0x14),
            .middle = {G<float>(viewport + 0x30), G<float>(viewport + 0x34)},
            .scale = {G<float>(viewport), G<float>(viewport + 0x14)},
            .depth_scale = -G<float>(projection + 0x28),
            .depth_offset = -G<float>(projection + 0x38)};
}

// the one the view about to be drawn was made with
scene::Camera CameraToCome() {
    uint32_t city = R32(kCity), views = R32(kViews);
    if (!city || !views || (city & 3u) || (views & 3u)) return {};
    uint32_t view = R32(city + kPlayerDrawn) * 2;
    return ReadCamera(views + kFirstView + view * kViewSize, 12);
}

// the game writes some of its drawing as commands of the graphics chip, which the runtime reads at the next call
void SendDrawing(X86Context& ctx) { CallGuest(ctx, kMakeSpace, {}); }

}  // namespace

// a view's picture is cleared and nothing is drawn in it. The clear of its depth goes again, for the copy now in use.
// Not right after the clear: the camera sets its angle a little later, another one while the view goes from one camera to
// the next
void BeginScene(X86Context& ctx, uint8_t*) {
    lightning::Step(CameraToCome());
    const bool detail = foliage::Wanted();
    if (!scene_pass::Wanted() && !ray_tracing::Any() && !car_paint::Wanted() && !detail) return;
    SendDrawing(ctx);
    scene::Camera camera = CameraToCome();
    if (car_paint::Wanted()) car_paint::SendBegin(camera);
    if (ray_tracing::Any()) ray_scene::SendBegin(camera);
    if (detail) foliage::SendBegin(camera);
    if (!scene_pass::Wanted()) return;
    scene_pass::SendBegin(camera);
    CallGuest(ctx, kClear, {kClearDepth, 0, std::bit_cast<uint32_t>(1.0f), 0});
}

// all of the view is drawn but the display that goes over it
void EndScene(X86Context& ctx, uint8_t*) {
    car_paint::SendEnd();
    if (!scene_pass::Wanted()) return;
    SendDrawing(ctx);
    scene_pass::SendEnd();
}

// the picture that cars reflect is made, and is still the one drawn to
void AfterPaintMap(X86Context& ctx, uint8_t*) {
    if (!paint_map::Wanted()) return;
    SendDrawing(ctx);
    paint_map::Send();
}

// the road is drawn, and on it the console's reflections, and no building is
void AfterRoad(X86Context& ctx, uint8_t*) {
    if (!wet_road::Wanted()) return;
    SendDrawing(ctx);
    wet_road::SendRoad(ReadCamera());
}

// the city and its cars are drawn, and no glow, haze or glass of theirs is
void AfterCity(X86Context& ctx, uint8_t*) {
    const bool streets = litter_pass::Wanted() || steam::Wanted() || low_mist::Wanted() || grass::Wanted();
    const bool detail = foliage::Wanted();
    bool in_air = puffs::Wanted() || rain::Wanted() || litter_pass::Wanted();
    bool pictured = city_lights::Wanted() || light_beams::Wanted() || low_mist::Wanted() || in_air;
    bool sky = clouds::Wanted() || lightning::Wanted() || sun_moon::Wanted() || sky_light::Any() ||
               sun_rays::Wanted() || night_sky::Wanted();
    if (!pictured && !car_paint::Wanted() && !distance_fog::Wanted() && !bounced_light::Wanted() && !sky && !streets &&
        !detail)
        return;
    SendDrawing(ctx);
    scene::Camera camera = ReadCamera();
    std::vector<light_sources::Light> seen;
    if (pictured || car_paint::Wanted()) {
        std::vector<light_sources::Light> lights = light_sources::Take(ctx, camera);
        if (pictured) seen = light_sources::Seen(camera, lights);
        car_paint::Keep(std::move(lights));
    }
    if (sky_light::Any()) sky_light::Send(camera);
    if (city_lights::Wanted()) city_lights::SendLights(camera, seen);
    if (bounced_light::Wanted()) bounced_light::Send(camera);
    if (streets) street_air::Step(camera.place);
    if (grass::Wanted()) grass::Send(camera);
    if (detail) foliage::Send();
    if (lightning::Wanted()) lightning::Send(camera);
    if (clouds::Wanted()) clouds::Send(camera);
    if (sun_moon::Wanted()) sun_moon::Send(camera);
    if (distance_fog::Wanted()) distance_fog::Send(camera);
    if (night_sky::Wanted()) night_sky::Send(ctx, camera);
    if (low_mist::Wanted()) low_mist::Send(camera, seen);
    if (steam::Wanted()) steam::Step(camera.place);
    if (litter_pass::Wanted()) litter_pass::Send(camera, seen);
    if (sun_rays::Wanted()) sun_rays::Send(camera);
    if (light_beams::Wanted()) light_beams::Send(camera, seen);
    if (puffs::Wanted()) puffs::Begin(camera, seen);
    if (rain::Wanted()) rain::Begin(camera, seen);
}

// the city, its cars and the glows of its lights are drawn, and no smoke or rain is
void AfterLights(X86Context& ctx, uint8_t*) {
    if (!wet_road::Wanted() && !ray_tracing::Any()) return;
    SendDrawing(ctx);
    if (wet_road::Wanted()) wet_road::SendScene();
    if (ray_tracing::Any()) d3d::Post(scene::kRaysEnd);
}

// smoke and rain are drawn too, and no spark, light trail or glare is
void AfterParticles(X86Context& ctx, uint8_t*) {
    if (!puffs::Wanted() && !rain::Wanted()) return;
    SendDrawing(ctx);
    puffs::Send();
    rain::Send();
}

// before each phase of the city, its bit in ebp
void BeforeCityPhase(X86Context& ctx, uint8_t*) {
    if (ctx.ebp == kLastPhase) car_shadow::EndFrame();
    if (ctx.ebp != kCarPhase) return;
    {
        static uint32_t last_sig = 0xFFFFFFFFu;
        const uint32_t cfg = R32(0x53F2E0u);
        const uint32_t city = (cfg && !(cfg & 3u)) ? R32(cfg) : 0xFFu;
        const uint32_t mode = (cfg && !(cfg & 3u)) ? R32(cfg + 0x18u) : 0xFFu;
        const uint32_t rules = R32(0x53F2D4u);
        const uint32_t sig = (city & 0xFFu) | ((mode & 0xFFu) << 8) | ((rules & 0xFFu) << 16);
        if (sig != last_sig) {
            last_sig = sig;
            const uint32_t garage_count = G<uint8_t>(0x53F80Cu);
            LOGI("scene: entering city render (city=%u, mode=%u, rules=%u, garage_cars=%u)", city, mode, rules,
                 garage_count);
        }
    }
    if (sky_light::Any() || sun_rays::Wanted() || rain::Wanted() || low_mist::Wanted() || grass::Wanted())
        city_shape::Gather(ctx);
    if (ray_tracing::Any()) ray_blocks::Teach(ctx, ReadCamera());
    if (!materials::Wanted() && !ambient_occlusion::Wanted() && !car_shadow::Wanted() && !city_lights::Wanted()) return;
    SendDrawing(ctx);
    scene::Camera camera = ReadCamera();
    if (materials::Wanted()) materials::Send(camera);
    if (ambient_occlusion::Wanted()) ambient_occlusion::Send(camera);
    if (car_shadow::Wanted()) car_shadow::Send(camera);
    if (city_lights::Wanted()) city_lights::SendCity(camera);
}
