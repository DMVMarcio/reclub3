#include "game/picture_hooks.h"

#include <memory>

#include "game/ambient_occlusion.h"
#include "game/car_shadow.h"
#include "game/city_lights.h"
#include "game/display_shader.h"
#include "game/distance_fog.h"
#include "game/gauges.h"
#include "game/fill_window.h"
#include "game/key_prompts.h"
#include "game/made_pictures.h"
#include "game/materials.h"
#include "game/menu_wall.h"
#include "game/paint_map.h"
#include "game/race_display.h"
#include "game/ray_occlusion.h"
#include "game/ray_reflections.h"
#include "game/ray_scene.h"
#include "game/scene.h"
#include "game/scene_pass.h"
#include "game/wet_road.h"
#include "game/wide_picture.h"
#include "gpu/render_hooks.h"
#include "kernel/memory.h"

namespace {

constexpr uint64_t kSceneCopy = 1ull << 62;  // of a target's key: above the sizes the runtime puts there

class Hooks final : public gpu::RenderHooks {
public:
    const gpu::ShaderHooks* Shaders() const override { return display_shader::Hooks(); }
    void Reset(gpu::RenderContext& context) override {
        ambient_occlusion::Reset();
        materials::Reset();
        wet_road::Reset();
        city_lights::Reset();
        paint_map::Reset();
        scene_pass::Reset(context);
        ray_occlusion::Reset();
        ray_reflections::Reset();
        ray_scene::Reset(context);
    }
    bool Settings() override { return scene_pass::Changed(); }
    bool TargetKey(const gpu::Surface& surface, bool, uint64_t& key) override {
        if (scene_pass::Mine(surface.data)) key |= kSceneCopy;
        return true;
    }
    void MakeTarget(const gpu::Surface& surface, bool depth, uint32_t, uint32_t gh, float& scale, uint32_t& samples,
                    DXGI_FORMAT& format) override {
        scale = menu_wall::TargetScale(surface.data, gh, scale);
        if (scene_pass::Mine(surface.data)) scene_pass::MakeTarget(depth, scale, samples, format);
    }
    // The runtime spreads the reading of a target larger than the one drawn to, as glows need when they are made
    // smaller. The wall's texture is 512 high and the picture 480, but it is a texture like others: spread, it blurs
    void Sample(uint32_t data, bool, int, uint64_t& key, float&, bool& spread) override {
        if (scene_pass::Mine(mem::PhysicalFromVirtual(data))) key |= kSceneCopy;
        if (menu_wall::IsTexture(mem::PhysicalFromVirtual(data))) spread = false;
    }
    bool Geometry(const gpu::State& state, gpu::Assembled& geometry) override {
        ray_scene::Draw(state, geometry);
        return true;
    }
    void Drawn(gpu::RenderContext& context, const gpu::State& state, const gpu::PixelKey&) override {
        ray_scene::Drawn(context, state);
    }
    bool Bound(gpu::RenderContext&, const gpu::State&, gpu::TargetBase*, gpu::TargetBase*,
               bool pretransformed) override {
        flat_ = pretransformed;
        return false;
    }
    void Viewport(const gpu::State& state, const gpu::TargetBase& target, float view[4], tagRECT& scissor) override {
        race_display::Viewport(target, view, scissor);
        if (scene_pass::Mine(state.rt.data)) scene_pass::Shift(view, flat_);
    }
    void Command(gpu::RenderContext& context, const gpu::State& state, uint32_t id, const float* values,
                 uint32_t count) override {
        switch (id) {
            case scene::kAmbientOcclusion:
                ambient_occlusion::Draw(context, state, values, count);
                break;
            case scene::kMaterials:
                materials::Draw(context, state, values, count);
                break;
            case scene::kCarShadows:
                car_shadow::Draw(context, state, values, count);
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
            case scene::kPaintMap:
                paint_map::Draw(context, state);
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
            case scene::kDisplayPart:
                race_display::Place(values, count);
                break;
            case scene::kRaysEnd:
                ray_reflections::DrawCars(context, state);
                ray_scene::End();
                break;
        }
    }
    gpu::Picture* Frame(gpu::RenderContext&, gpu::TargetBase&) override {
        fill_window::EndFrame();
        materials::Forget();
        return nullptr;
    }
    const uint8_t* TitleClear(const gpu::State& state, uint32_t& count, const uint8_t* rects) override {
        return race_display::Clear(state, count, rects);
    }
    bool TitleDraw(gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride) override {
        bool kept = key_prompts::Draw(state, vertices, stride);
        wide_picture::Draw(state, vertices, stride);
        gauges::Draw(state);
        scene_pass::BeforeDraw(state);
        return kept;
    }
    void TitleDrawn(gpu::State& state) override {
        scene_pass::AfterDraw(state);
        gauges::Drawn(state);
        key_prompts::Drawn(state);
        wide_picture::Drawn(state);
    }

private:
    bool flat_ = false;  // the draw's vertices are in the picture's pixels, not in the world
};

}  // namespace

namespace picture_hooks {

void Init() {
    gpu::SetRenderHooks(std::make_unique<Hooks>());
    made_pictures::Init();
}

}  // namespace picture_hooks
