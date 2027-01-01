#pragma once
// A game's additions to the renderer: hooks at fixed points of the console path, the same on Direct3D 12, Direct3D 11
// and Vulkan, none of which run without one
#include <dxgiformat.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "gpu/shaders.h"
#include "gpu/state.h"
#include "gpu/target.h"
#include "gpu/texture.h"

struct tagRECT;

namespace gpu {

struct Assembled;  // gpu/vertex.h
struct PsoKey;     // gpu/backend_common.h

// an image a pass reads or draws, in the renderer's own form
// HDR10 output as the player likes it, over what Windows tells of the display. Any thread
struct HdrTaste {
    uint32_t peak = 0, white = 0;  // nits, 0 for Windows' own
    uint32_t highlights = 100;     // percent of the way from white to the peak that the brightest parts go
};
inline HdrTaste g_hdr_taste;
bool HdrOn();  // the window's display takes it

struct Picture {
    uint32_t w = 0;
    uint32_t h = 0;
    DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
};

// how a pass's colour goes over its target; all but None keep the target's alpha
enum class PassBlend : uint8_t {
    None,
    Over,      // premultiplied colour
    Alpha,     // weighed by the source's alpha
    Multiply,  // the target times the source
    Add,
    Max,  // the larger of both, as a depth test would keep
};

// a full screen triangle, or `vertices` of triangles its vertex shader places by SV_VertexID, in shader model 5 HLSL:
// constants at b1, pictures at t0 to t3, a linear sampler at s0 and a
// point one at s1
struct PassInfo {
    const char* hlsl = nullptr;
    const char* vs = "vs";
    const char* ps = "psmain";
    const Picture* in[4] = {};
    const void* constants = nullptr;
    size_t bytes = 0;  // of constants, up to kPassBytes
    PassBlend blend = PassBlend::None;
    int32_t rect[4] = {};  // left, top, right and bottom of what it draws, all of the target when right is 0
    uint32_t vertices = 3;
    bool vertex_reads = false;  // its vertex shader reads the pictures too, by Load
};
constexpr size_t kPassBytes = 16384;  // the least that Vulkan lets a shader see at once

// by the source's text, which a game may build as it runs
inline uint64_t PassSourceHash(const PassInfo& p) {
    uint64_t h = Hash(p.hlsl, std::strlen(p.hlsl));
    h = Hash(p.vs, std::strlen(p.vs), h);
    return Hash(p.ps, std::strlen(p.ps), h);
}

// of the uncompressed formats a picture can be made in
inline uint32_t TexelBytes(DXGI_FORMAT f) {
    switch (f) {
        case DXGI_FORMAT_R8_UNORM: return 1;
        case DXGI_FORMAT_R8G8_UNORM:
        case DXGI_FORMAT_R16_FLOAT: return 2;
        case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
        case DXGI_FORMAT_R32G32B32A32_FLOAT: return 16;
        default: return 4;
    }
}

// what the renderer lends the hooks, on the render thread
class RenderContext {
public:
    virtual app::Renderer Api() const = 0;
    // a picture passes read and draw, holding pixels when given, else black; null when it can't be made. The renderer
    // keeps it until ReleasePicture or the next RenderHooks::Reset
    virtual Picture* MakePicture(uint32_t w, uint32_t h, DXGI_FORMAT fmt, const void* pixels = nullptr,
                                 uint32_t pitch = 0) = 0;
    virtual void ReleasePicture(Picture* p) = 0;
    // what a target holds, a multisampled one resolved, for passes to read until the hook returns; null on failure
    virtual Picture* ReadTarget(TargetBase& t) = 0;
    // a copy of it, to read while drawing into it
    virtual Picture* CopyTarget(TargetBase& t) = 0;
    // a depth target's stencil as R8, 1 for 255, until the next call; null on failure
    virtual Picture* ReadStencil(TargetBase& t) = 0;
    // the target a surface was drawn into, null when nothing drew there
    virtual TargetBase* FindTarget(const Surface& s, bool depth) = 0;
    // into a picture of MakePicture's or a colour target; false when its shaders failed
    virtual bool RunPass(const PassInfo& p, Picture& out) = 0;
    virtual bool RunPass(const PassInfo& p, TargetBase& out) = 0;
    // the depth another depth target holds, as ReadTarget gave it, over all of this one; its stencil stays
    virtual bool PutDepth(Picture& from, TargetBase& to) = 0;
    // from Drawn, before any pass: the same draw into a picture of the target's size, untested and unblended, with
    // a pixel shader changed from PixelHlsl's; false when it failed
    virtual bool Redraw(const std::string& pixel_hlsl, Picture& out) = 0;
    // starts reading one texel of a MakePicture picture; true when texel got one asked for some frames before
    virtual bool ReadTexel(Picture& p, uint32_t x, uint32_t y, void* texel) = 0;
    // for libraries that record into the renderer's own command list, on Direct3D 12 alone: the device and the list, null
    // elsewhere; a picture's resource, ready for shaders to read or, one of R8G8B8A8 or of four floats of 16 or 32 bits, to write in any order; and
    // after such a library, which leaves its own state bound, NativeDone
    struct NativeList {
        void* device = nullptr;
        void* list = nullptr;
    };
    virtual NativeList Native() { return {}; }
    // the same on Vulkan, where NativePicture and NativeTexture give a VkImageView, one to write in the general layout,
    // and the list is outside of any rendering. `rays`: with VK_KHR_ray_query and what it needs, without which there
    // are neither
    struct VulkanList {
        void* instance = nullptr;
        void* physical = nullptr;
        void* device = nullptr;
        void* list = nullptr;
        bool rays = false;
    };
    virtual VulkanList NativeVulkan() { return {}; }
    // a picture for the compute shaders of a library, in VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL or, to write, the
    // general layout: a VkImage, its VkImageView and VkFormat
    struct VulkanImage {
        void* image = nullptr;
        void* view = nullptr;
        uint32_t format = 0;
    };
    virtual VulkanImage NativeImage(Picture& /*p*/, bool /*write*/) { return {}; }
    virtual void* NativePicture(Picture& /*p*/, bool /*write*/) { return nullptr; }
    virtual void NativeDone() {}
    // from Drawn: the ID3D12Resource of the texture a stage read, for pixel shaders to read; null for none, or a target
    virtual void* NativeTexture(int /*stage*/) { return nullptr; }
    // the same, which lives as long as this is held
    virtual std::shared_ptr<void> KeepTexture(int /*stage*/) { return nullptr; }
    // what is drawn from here on counts as this part of the frame's time on the GPU (core/cost.h)
    virtual void Mark(uint8_t /*part*/) {}
    virtual void Capture(TargetBase& t, const char* tag, float mul) = 0;  // F3: saves t as NNNN_tag_data
    virtual float Scale() const = 0;                                      // render scale
    virtual void GuestSize(uint32_t& w, uint32_t& h) const = 0;           // the title's back buffer
    virtual uint64_t Presents() const = 0;

protected:
    ~RenderContext() = default;
};

// What RenderHooks::Between made, in the order of its time. `after`: when it is shown, in parts of a frame's time from
// this one's being drawn
struct MadePictures {
    static constexpr size_t kMost = 5;
    struct Made {
        Picture* picture;
        float after;
    };
    std::array<Made, kMost> made{};
    size_t count = 0;
    float frame_after = 0;    // when the frame itself is
    bool frame_shown = true;  // false: those before it and after it stand for it
};

class RenderHooks {
public:
    virtual ~RenderHooks() = default;
    virtual const ShaderHooks* Shaders() const { return nullptr; }
    // settings at init and each present; true remakes every target
    virtual bool Settings() { return false; }
    // a renderer started, or dropped its targets for a remake: every Picture is gone
    virtual void Reset(RenderContext&) {}
    // the renderer is about to go, and its device with it
    virtual void Stopping() {}
    // extensions the hooks' libraries want on Vulkan, taken where there are: of the instance, before there is one (both
    // null), or of that VkPhysicalDevice
    virtual std::vector<std::string> VulkanExtensions(void* /*instance*/, void* /*physical*/) { return {}; }
    // a surface looked up as a target: false leaves it unbound, bits set in key pick another copy of it
    virtual bool TargetKey(const Surface&, bool /*depth*/, uint64_t& /*key*/) { return true; }
    // a new target of gw x gh: its scale and samples as the settings have them, fmt of a colour target
    virtual void MakeTarget(const Surface&, bool /*depth*/, uint32_t /*gw*/, uint32_t /*gh*/, float& /*scale*/,
                            uint32_t& /*samples*/, DXGI_FORMAT& /*fmt*/) {}
    virtual void BeginDraw(const State&) {}
    virtual void EndDraw() {}
    // a draw's vertices and indices, which may be pointed at the hooks' own copies; false leaves the draw out
    virtual bool Geometry(const State&, Assembled&) { return true; }
    // targets bound for a draw; true when it used the context, which binds them again
    virtual bool Bound(RenderContext&, const State&, TargetBase* /*rt*/, TargetBase* /*ds*/, bool /*pretransformed*/) {
        return false;
    }
    // stage samples surface data: key picks the copy, k its texels per render scale texel, box allows the spread taps
    virtual void Sample(uint32_t /*data*/, bool /*depth*/, int /*stage*/, uint64_t& /*key*/, float& /*k*/,
                        bool& /*box*/) {}
    // bound: the target, or a texture with the flags Decoded gave it
    virtual void Sampled(const TextureDesc&, const TargetBase*, uint8_t /*flags*/, TexInfo&) {}
    // a texture level decoded for upload
    virtual void Decoded(const TextureDesc&, const FormatInfo&, uint32_t /*face*/, uint32_t /*level*/,
                         const std::vector<uint8_t>& /*px*/, uint32_t /*pitch*/, uint8_t& /*flags*/) {}
    // a draw's blend, depth, stencil and rasterizer states, with the console's values
    virtual void Pipeline(const State&, PsoKey&, uint32_t& /*stencil_ref*/) {}
    // a draw's constants, all filled in: the vertex registers as uploaded, then the rest; src_blend 1 without blending
    virtual void Constants(float (*/*vsc*/)[4], DrawConstants&, const TargetBase* /*rt*/, uint32_t /*src_blend*/) {}
    // a draw's viewport (x, y, width, height) and scissor, in pixels of the bound target
    virtual void Viewport(const State&, const TargetBase&, float /*view*/[4], tagRECT& /*scissor*/) {}
    // a draw is done
    virtual void Drawn(RenderContext&, const State&, const PixelKey&) {}
    // a target with range other than 1 is read, copied or presented
    virtual void Resolve(RenderContext&, TargetBase&) {}
    // what the game sent with d3d::Post, in order with its draws: n values at p, the state as it was then
    virtual void Command(RenderContext&, const State&, uint32_t /*id*/, const float* /*p*/, uint32_t /*n*/) {}
    // at present, the picture to show in place of the target; null shows the target
    virtual Picture* Frame(RenderContext&, TargetBase&) { return nullptr; }

    // while g_frame_pairs asks for them, on Direct3D 12 and Vulkan: the pictures between the last frame shown and this one, of the
    // same size; none when there is none to make. With g_frame_presenter: its last chance to be told of the frame
    virtual MadePictures Between(RenderContext&, Picture& /*shown*/) { return {}; }

    // on the title's thread, as it calls Direct3D

    // a draw may change the state, gpu::MarkSimple for its simple ones, and vertices the title gave in the call (null
    // for vertex buffers, stride bytes apiece); false leaves the draw out
    virtual bool TitleDraw(State&, std::vector<uint32_t>* /*vertices*/, uint32_t /*stride*/) { return true; }
    // after every TitleDraw, to put the state back
    virtual void TitleDrawn(State&) {}
    // the rects a clear of what flags tell covers, count D3DRECTs or the viewport when null, and count with them
    virtual const uint8_t* TitleClear(const State&, uint32_t /*flags*/, uint32_t& /*count*/, const uint8_t* rects) {
        return rects;
    }
};

inline std::unique_ptr<RenderHooks> g_render_hooks;

inline std::atomic<bool> g_frame_pairs{false};  // the title: show Between's pictures

// A library that shows the frames itself, with pictures of its own between them, on Direct3D 12. Render thread
class FramePresenter {
public:
    virtual bool Begin(void** factory) = 0;  // an IDXGIFactory4, for one of its own to make the swap chain; false: not now
    virtual void End() = 0;                  // that swap chain is gone
    virtual void Pause() = 0;                // the window is about to change: the next frames alone
    virtual void Presenting(bool begins) = 0;

protected:
    ~FramePresenter() = default;
};
inline FramePresenter* g_frame_presenter = nullptr;  // from RenderHooks::Settings: goes before g_frame_pairs
inline std::atomic<uint32_t> g_frames_shown{0};      // since the start, while there are pairs
inline std::atomic<float> g_frame_pairs_busy{0.0f};  // milliseconds a frame takes the GPU, while there are pairs

// from GameInfo::init
inline void SetRenderHooks(std::unique_ptr<RenderHooks> h) {
    g_render_hooks = std::move(h);
    g_shader_hooks = g_render_hooks ? g_render_hooks->Shaders() : nullptr;
}

}  // namespace gpu
