#include "game/picture_hooks.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN  // without its `small`
#include <windows.h>

#include <memory>
#include <utility>

#include "common/ray_tracing.h"
#include "game/ambient_occlusion.h"
#include "game/bounced_light.h"
#include "game/car_paint.h"
#include "game/car_shadow.h"
#include "game/car_wear.h"
#include "game/city_lights.h"
#include "game/city_mirror.h"
#include "game/city_shape.h"
#include "game/clouds.h"
#include "game/display_shader.h"
#include "game/distance_fog.h"
#include "game/foliage.h"
#include "game/frame_between.h"
#include "game/frame_time.h"
#include "game/grass.h"
#include "game/hot_air.h"
#include "game/light_beams.h"
#include "game/live_signs.h"
#include "game/lightning.h"
#include "game/litter_pass.h"
#include "game/low_mist.h"
#include "game/gauges.h"
#include "game/fill_window.h"
#include "game/glow_blur.h"
#include "game/key_prompts.h"
#include "game/made_pictures.h"
#include "game/materials.h"
#include "game/mod_objects.h"
#include "game/night_sky.h"
#include "game/menu_wall.h"
#include "game/paint_map.h"
#include "game/puffs.h"
#include "game/race_display.h"
#include "game/rain.h"
#include "game/real_depth.h"
#include "game/ray_occlusion.h"
#include "game/ray_reflections.h"
#include "game/ray_scene.h"
#include "game/scene.h"
#include "game/scene_pass.h"
#include "game/sky_light.h"
#include "game/smoke_shade.h"
#include "game/sun_casters.h"
#include "game/sun_moon.h"
#include "game/sun_rays.h"
#include "game/tyre_marks.h"
#include "game/water.h"
#include "game/wet_road.h"
#include "game/wide_picture.h"
#include "game/window_rooms.h"
#include "game/worn_road.h"
#include "gpu/render_hooks.h"
#include "kernel/memory.h"
#include "upscale/dlss.h"

namespace {

constexpr uint64_t kSceneCopy = 1ull << 62, kGlowCopy = 1ull << 63;  // of a target's key: above the runtime's sizes

// a pixel shader's variant and a vertex shader's; the others are of window_rooms and car_paint
constexpr uint32_t kDisplay = 1, kPainted = 1;

class Shaders final : public gpu::ShaderHooks {
public:
    uint32_t VertexVariant(const gpu::State& state) const override {
        if (mod_objects::Drawing()) return mod_objects::kVariant;
        if (const uint32_t sheet = water::Variant(state)) return sheet;
        if (const uint32_t tree = foliage::Variant()) return tree;
        if (const uint32_t road = worn_road::Variant(state)) return road;
        if (const uint32_t sign = live_signs::Variant(state)) return sign;
        if (car_paint::Variant(state)) return kPainted;
        return window_rooms::Variant(state) | real_depth::Variant(state);
    }
    std::string Vertex(std::string hlsl, uint32_t variant) const override {
        if (variant & real_depth::kVariant) {  // one with windows passes on the same
            return real_depth::Vertex(std::move(hlsl));
        }
        if (variant == water::kVariant || variant == water::kFoamVariant) return water::Vertex(std::move(hlsl));
        if (variant == mod_objects::kVariant) return mod_objects::Vertex(std::move(hlsl));
        if (variant == foliage::kVariant) return foliage::Vertex(std::move(hlsl));
        if (variant == worn_road::kVariant) return worn_road::Vertex(std::move(hlsl));
        if (variant == live_signs::kVariant) return live_signs::Vertex(std::move(hlsl));
        return variant == kPainted ? car_paint::Vertex(std::move(hlsl)) : window_rooms::Vertex(std::move(hlsl));
    }
    uint32_t PixelVariant(const gpu::State& state) const override {
        if (mod_objects::Drawing()) return 0;
        if (display_shader::Wanted(state)) return kDisplay;
        if (const uint32_t sheet = water::Variant(state)) return sheet;
        if (const uint32_t tree = foliage::Variant()) return tree;
        if (const uint32_t road = worn_road::Variant(state)) return road;
        if (const uint32_t sign = live_signs::Variant(state)) return sign;
        uint32_t paint = car_paint::Variant(state);
        return paint ? paint : window_rooms::Variant(state) | real_depth::Variant(state);
    }
    std::string Pixel(std::string hlsl, uint32_t variant) const override {
        if (variant == kDisplay) return display_shader::Pixel(std::move(hlsl));
        if (variant & real_depth::kVariant) {
            hlsl = real_depth::Pixel(std::move(hlsl));
            variant &= ~real_depth::kVariant;
            if (!variant) return hlsl;
        }
        if (variant == water::kVariant || variant == water::kFoamVariant) return water::Pixel(std::move(hlsl), variant);
        if (variant == foliage::kVariant) return foliage::Pixel(std::move(hlsl));
        if (variant == window_rooms::kVariant) return window_rooms::Pixel(std::move(hlsl));
        if (variant == worn_road::kVariant) return worn_road::Pixel(std::move(hlsl));
        if (variant == live_signs::kVariant) return live_signs::Pixel(std::move(hlsl));
        return car_paint::Pixel(std::move(hlsl), variant);
    }
};

// the part of the frame that a pass of ours is; those of the picture's end tell theirs apart themselves
frame_parts::Part PartOf(uint32_t id) {
    using namespace frame_parts;
    switch (id) {
        case scene::kAmbientOcclusion:
            return kAmbientOcclusion;
        case scene::kMaterials:
        case scene::kWater:
        case scene::kUnderWater:
        case scene::kSeaHaze:
        case scene::kTyreMarks:
            return kSurfaces;
        case scene::kCarShadows:
            return kCarShadows;
        case scene::kWetRoad:
        case scene::kReflections:
            return kWetRoad;
        case scene::kCityDrawn:
        case scene::kLights:
            return kLights;
        case scene::kFog:
            return kFog;
        case scene::kBouncedLight:
            return kBouncedLight;
        case scene::kLightBeams:
            return kLightBeams;
        case scene::kPuffs:
        case scene::kSmokeShade:
        case scene::kHotAir:
            return kSmoke;
        case scene::kRain:
            return kRain;
        case scene::kClouds:
            return kClouds;
        case scene::kSkyLight:
        case scene::kSunCasters:
            return kSkyLight;
        case scene::kSunRays:
            return kSunRays;
        case scene::kLowMist:
            return kLowMist;
        case scene::kNightSky:
            return kNightSky;
        case scene::kSunMoon:
            return kSunMoon;
        case scene::kFlash:
            return kLightning;
        case scene::kGrass:
            return kGrass;
        case scene::kLitter:
            return kLitter;
        case scene::kPaintMap:
        case scene::kCityMirror:
            return kCarPicture;
        case scene::kRaysBegin:
        case scene::kRayBlock:
            return kRayScene;
        case scene::kRaysEnd:
            return kRayCars;
        case scene::kGlowPictures:
        case scene::kGlowBlur:
            return kEffects;
        case scene::kSolid:
            return kUpscaling;
        default:
            return kRest;
    }
}

class Hooks final : public gpu::RenderHooks {
public:
    const gpu::ShaderHooks* Shaders() const override {
        static const ::Shaders shaders;
        return &shaders;
    }
    void Stopping() override {
        ray_scene::Stop();
        scene_pass::Stopping();
    }
    std::vector<std::string> VulkanExtensions(void* instance, void* physical) override {
        return dlss::Extensions(instance, physical);
    }
    void Reset(gpu::RenderContext& context) override {
        ambient_occlusion::Reset();
        materials::Reset();
        wet_road::Reset();
        water::Reset();
        city_lights::Reset();
        light_beams::Reset();
        clouds::Reset();
        city_shape::Reset();
        sky_light::Reset();
        sun_casters::Reset();
        smoke_shade::Reset();
        low_mist::Reset();
        grass::Reset();
        foliage::Reset();
        bounced_light::Reset();
        paint_map::Reset();
        city_mirror::Reset();
        scene_pass::Reset(context);
        ray_occlusion::Reset();
        ray_reflections::Reset();
        ray_scene::Reset(context);
    }
    bool Settings() override {
        frame_between::Settings();
        return scene_pass::Changed();
    }
    gpu::MadePictures Between(gpu::RenderContext& context, gpu::Picture& shown) override {
        return frame_between::Make(context, shown);
    }
    bool TargetKey(const gpu::Surface& surface, bool depth, uint64_t& key) override {
        if (scene_pass::Mine(surface.data)) key |= kSceneCopy;
        if (!depth && glow_blur::Mine(surface)) key |= kGlowCopy;
        return true;
    }
    void MakeTarget(const gpu::Surface& surface, bool depth, uint32_t, uint32_t gh, float& scale, uint32_t& samples,
                    DXGI_FORMAT& format) override {
        scale = menu_wall::TargetScale(surface.data, gh, scale);
        if (scene_pass::Mine(surface.data)) scene_pass::MakeTarget(depth, scale, samples, format);
        if (!depth && glow_blur::Mine(surface)) scale = std::min(scale, 1.0f), samples = 1;
    }
    // The runtime spreads the reading of a target larger than the one drawn to, as glows need when they are made
    // smaller. The wall's texture is 512 high and the picture 480, but it is a texture like others: spread, it blurs
    void Sample(uint32_t data, bool, int, uint64_t& key, float&, bool& spread) override {
        if (scene_pass::Mine(mem::PhysicalFromVirtual(data))) key |= kSceneCopy;
        if (glow_blur::Reads(mem::PhysicalFromVirtual(data))) key |= kGlowCopy;
        if (menu_wall::IsTexture(mem::PhysicalFromVirtual(data))) spread = false;
    }
    bool Geometry(const gpu::State& state, gpu::Assembled& geometry) override {
        draws_++;
        const bool ours = mod_objects::Drawing();
        if (ours) mod_objects::Dress(geometry);
        if (city_shape::Take(state, geometry)) return false;
        if (ray_tracing::Any()) {
            cost::Scope rays(cost::kRenderer, frame_parts::kRayScene);
            ray_scene::Draw(state, geometry);
        }
        sun_casters::Draw(state, geometry);
        if (sun_casters::Learning() && !ray_scene::Learning()) return false;
        if (ours) return true;
        if (foliage::Watched()) {
            cost::Scope trees(cost::kRenderer, frame_parts::kTrees);
            foliage::Draw(state, geometry);
        }
        live_signs::Draw(state, geometry);
        return true;
    }
    void Drawn(gpu::RenderContext& context, const gpu::State& state, const gpu::PixelKey&) override {
        ray_scene::Drawn(context, state);
    }
    bool Bound(gpu::RenderContext& context, const gpu::State&, gpu::TargetBase*, gpu::TargetBase*,
               bool pretransformed) override {
        flat_ = pretransformed;
        frame_time::BeforeDraw(context, foliage::Variant() != 0);
        return false;
    }
    void Viewport(const gpu::State& state, const gpu::TargetBase& target, float view[4], tagRECT& scissor) override {
        race_display::Viewport(target, view, scissor);
        if (ray_scene::Learning()) scissor = {};  // it is not to be seen
        if (scene_pass::Mine(state.rt.data)) scene_pass::Shift(view, flat_);
    }
    void Constants(float (*registers)[4], gpu::DrawConstants&, const gpu::TargetBase*, uint32_t) override {
        if (mod_objects::Drawing()) return mod_objects::Constants(registers);
        car_paint::Constants(registers);
        foliage::Constants(registers);
        live_signs::Constants(registers);
    }
    void Command(gpu::RenderContext& context, const gpu::State& state, uint32_t id, const float* values,
                 uint32_t count) override {
        frame_time::Pass pass(context, PartOf(id));
        switch (id) {
            case scene::kPart:
                frame_time::Turned(context, values, count);
                break;
            case scene::kFrameNumber:
                frame_between::Drawing(values);
                break;
            case scene::kModPiece:
                mod_objects::Begin(values, count);
                break;
            case scene::kAmbientOcclusion:
                ambient_occlusion::Draw(context, state, values, count);
                break;
            case scene::kMaterials:
                materials::Draw(context, state, values, count);
                break;
            case scene::kCarShadows:
                car_shadow::Draw(context, state, values, count);
                break;
            case scene::kWater:
                water::Draw(context, state, values, count);
                break;
            case scene::kUnderWater:
                water::DrawUnder(context, state, values, count);
                break;
            case scene::kSeaHaze:
                water::DrawHaze(context, state);
                break;
            case scene::kWetRoad:
                wet_road::Mark(context, state, values, count);
                break;
            case scene::kReflections:
                wet_road::Draw(context, state);
                break;
            case scene::kCityDrawn:
                city_lights::Mark(context, state, values, count);
                break;
            case scene::kLights:
                city_lights::Draw(context, state, values, count);
                break;
            case scene::kFog:
                distance_fog::Draw(context, state, values, count);
                break;
            case scene::kBouncedLight:
                bounced_light::Draw(context, state, values, count);
                break;
            case scene::kLightBeams:
                light_beams::Draw(context, state, values, count);
                break;
            case scene::kPuffs:
                puffs::Draw(context, state, values, count);
                break;
            case scene::kSolid:
                scene_pass::KeepSolid(context, state);
                break;
            case scene::kSmokeShade:
                smoke_shade::Make(context, values, count);
                break;
            case scene::kRain:
                rain::Draw(context, state, values, count);
                break;
            case scene::kClouds:
                clouds::Draw(context, state, values, count);
                break;
            case scene::kSkyLight:
                sky_light::Draw(context, state, values, count);
                break;
            case scene::kSunCasters:
                sun_casters::Begin(context, state, values, count);
                break;
            case scene::kSunRays:
                sun_rays::Keep(values, count);
                break;
            case scene::kLowMist:
                low_mist::Draw(context, state, values, count);
                break;
            case scene::kNightSky:
                night_sky::Draw(context, state, values, count);
                break;
            case scene::kGrass:
                grass::Draw(context, state, values, count);
                break;
            case scene::kFoliageBegin:
                foliage::Begin(state, values, count);
                break;
            case scene::kLitter:
                litter_pass::Draw(context, state, values, count);
                break;
            case scene::kSunMoon:
                sun_moon::Draw(context, state, values, count);
                break;
            case scene::kFlash:
                lightning::Draw(context, state, values, count);
                break;
            case scene::kCityShape:
                city_shape::Command(values, count);
                break;
            case scene::kPaintMap:
                if (!city_mirror::Draw(context, state, car_paint::Eye()) && paint_map::Wanted())
                    paint_map::Draw(context, state);
                break;
            case scene::kGlowPictures:
                glow_blur::Making(count != 0);
                break;
            case scene::kGlowBlur:
                glow_blur::Draw(context, state, values, count);
                break;
            case scene::kCityMirror:
                city_mirror::Take(context, state, values, count);
                break;
            case scene::kShape:
                fill_window::Shown(values, count);
                break;
            case scene::kSceneBegin:
                scene_pass::Begin(context, state, values, count);
                break;
            case scene::kSceneEnd:
                scene_pass::End(context, state, values, count);
                break;
            case scene::kRaysBegin:
                ray_scene::Begin(context, state, values, count);
                break;
            case scene::kCarPaint:
                car_paint::Begin(values, count);
                break;
            case scene::kCarWear:
                car_wear::Keep(values, count);
                break;
            case scene::kTyreMarks:
                tyre_marks::Draw(context, state, values, count);
                break;
            case scene::kHotAir:
                hot_air::Draw(context, state, values, count);
                break;
            case scene::kDisplayPart:
                race_display::Place(values, count);
                break;
            case scene::kRayBlock:
                if (ray_tracing::Any()) ray_scene::Learn(values, count);
                sun_casters::Learn(values, count, !ray_tracing::Any());
                break;
            case scene::kRaysEnd:
                ray_reflections::DrawCars(context, state);
                ray_scene::End();
                break;
        }
    }
    gpu::Picture* Frame(gpu::RenderContext&, gpu::TargetBase&) override {
        frame_parts::g_counts[frame_parts::kDraws] = std::exchange(draws_, 0);
        fill_window::EndFrame();
        foliage::EndView();
        materials::Forget();
        return nullptr;
    }
    const uint8_t* TitleClear(const gpu::State& state, uint32_t flags, uint32_t& count, const uint8_t* rects) override {
        return race_display::Clear(state, flags, count, rects);
    }
    bool TitleDraw(gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride) override {
        city_shape::BeforeDraw();
        if (puffs::Take(state, vertices, stride) || rain::Take(state, vertices, stride)) return false;
        bool kept = key_prompts::Draw(state, vertices, stride);
        wide_picture::Draw(state, vertices, stride);
        gauges::Draw(state, vertices, stride);
        scene_pass::BeforeDraw(state);
        water::BeforeDraw(state);
        car_paint::BeforeDraw(state);
        window_rooms::BeforeDraw(state);
        worn_road::BeforeDraw(state);
        real_depth::BeforeDraw(state);
        live_signs::BeforeDraw(state);
        return kept;
    }
    void TitleDrawn(gpu::State& state) override {
        live_signs::AfterDraw(state);
        real_depth::AfterDraw(state);
        worn_road::AfterDraw(state);
        window_rooms::AfterDraw(state);
        car_paint::AfterDraw(state);
        water::AfterDraw(state);
        scene_pass::AfterDraw(state);
        gauges::Drawn(state);
        key_prompts::Drawn(state);
        wide_picture::Drawn(state);
    }

private:
    uint32_t draws_ = 0;  // of the game, in this frame
    bool flat_ = false;   // the draw's vertices are in the picture's pixels, not in the world
};

}  // namespace

namespace picture_hooks {

void Init() {
    gpu::SetRenderHooks(std::make_unique<Hooks>());
    made_pictures::Init();
}

}  // namespace picture_hooks
