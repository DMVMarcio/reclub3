#include "game/menu_wall.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <utility>

#include "app/app.h"
#include "game/menus.h"
#include "gpu/simple_dirty.h"
#include "kernel/memory.h"
#include "menu/controls_screen.h"
#include "menu/fine_letters.h"
#include "xdk/d3d8.h"

using namespace kernel;

namespace {

using Point = std::array<float, 3>;

constexpr uint32_t kWall = 0x501234;  // [kWall]: its texture, its depth buffer, its four corners in the city
constexpr uint32_t kCorners = 8;
constexpr uint32_t kSurfaceData = 0x24;  // of a texture object, its physical address
constexpr float kEdge = 0.01f;           // the corners take the texture from here to 1 - kEdge
constexpr float kTextureSize = 512;      // in the console's pixels, more with the render resolution
constexpr float kDetail = 3;             // the lines are laid out this much finer, so that their soft edges are too

constexpr uint32_t kFly = 0x158AB0;  // thiscall(position, look at) on [kFlash]: the camera goes there

// The game adds the texture to the wall, as light. That suits its bright texts on nothing, but the wall would shine
// through whatever is dark: ours takes the wall away where it draws, by the texture's alpha. The game keeps the blending
// it wants, the one the device has, and a bit that says they differ (0xE2B90 makes them agree before a draw).
constexpr uint32_t kBlending = 0x507A94, kBlendingSet = 0x507B1C;
constexpr uint32_t kChangedStates = 0x507BA4, kBlendingChanged = 8;
constexpr uint32_t kAddition = 1;
constexpr uint32_t kCovering = 0x03030000 | 0x4000 | 1;  // 0x4000: the two factors as they are, here 1 - alpha and 1

constexpr uint32_t kClear = 0x4156A0;  // stdcall(rectangles, them, what, color, z, stencil)
constexpr uint32_t kClearColor = 0xF0;
constexpr uint32_t kDrawIndexedUp = 0x4176E0;  // stdcall(primitive, count, indices, vertices, stride)
constexpr uint32_t kRenderState = 0x422AE0, kTextureState = 0x4228E0;  // the library's own copies, read by each draw
constexpr uint32_t kTriangles = 5, kScreenColorTexture = 0x144;        // D3DFVF_XYZRHW | DIFFUSE | TEX1

struct Vertex {
    float x, y, z, rhw;
    uint32_t color;
    float u, v;
};
constexpr uint32_t kMostVertices = 0x8000, kMostIndices = 3 * kMostVertices;

std::atomic<uint32_t> g_color = 0, g_depth = 0;  // the data of the wall's texture and of its depth buffer
uint32_t g_vertices = 0, g_indices = 0, g_texture = 0;
ImVec2 g_texture_size;

uint32_t Allocate(uint32_t bytes) {
    uint32_t at = mem::AllocContiguous(bytes, 0, 0xFFFFFFFF, 0x1000);
    mem::LeaveOut(bytes);
    return at;
}

uint32_t Argb(ImU32 c) { return (c & 0xFF00FF00) | (c & 0xFF) << 16 | (c >> 16 & 0xFF); }

// drawing over a texture without depth, for as long as this lives; then the game finds its states as they were
class FlatState {
public:
    FlatState() : state_(d3d::State()) {
        kept_ = state_;
        std::memcpy(render_.data(), HostPtr(kRenderState), sizeof(render_));
        std::memcpy(texture_.data(), HostPtr(kTextureState), sizeof(texture_));
        constexpr uint32_t kAdd = 0x8006, kSmooth = 0x1D01, kSolid = 0x1B02;
        using Setting = std::pair<uint32_t, uint32_t>;
        for (auto [method, value] : {Setting{gpu::kMAlphaTestEnable, 0u}, Setting{gpu::kMBlendEnable, 1u},
                                     Setting{gpu::kMBlendOp, kAdd}, Setting{gpu::kMZWriteEnable, 0u},
                                     Setting{gpu::kMShadeMode, kSmooth}, Setting{gpu::kMPsCombinerCount, 0u}})
            state_.simple[method / 4] = value;
        gpu::MarkAllSimple();
        for (auto [index, value] :
             {Setting{gpu::kRsFogEnable, 0u}, Setting{gpu::kRsLighting, 0u}, Setting{gpu::kRsSpecularEnable, 0u},
              Setting{gpu::kRsZEnable, 0u}, Setting{gpu::kRsStencilEnable, 0u}, Setting{gpu::kRsCullMode, 0u},
              Setting{gpu::kRsFillMode, kSolid}})
            W32(kRenderState + index * 4, value);
        constexpr uint32_t kClamp = 3, kLinear = 2, kDisable = 1, kModulate = 4, kTexture = 2, kDiffuse = 0,
                           kCurrent = 1;
        std::array<uint32_t, gpu::kTssCount> stage{};
        stage[gpu::kTssAddressU] = stage[gpu::kTssAddressV] = stage[gpu::kTssAddressW] = kClamp;
        stage[gpu::kTssMagFilter] = stage[gpu::kTssMinFilter] = kLinear;
        stage[gpu::kTssColorOp] = stage[gpu::kTssAlphaOp] = kModulate;
        stage[gpu::kTssColorArg1] = stage[gpu::kTssAlphaArg1] = kTexture;
        stage[gpu::kTssColorArg2] = stage[gpu::kTssAlphaArg2] = kDiffuse;
        stage[gpu::kTssResultArg] = kCurrent;
        std::memcpy(HostPtr(kTextureState), stage.data(), sizeof(stage));
        W32(kTextureState + (gpu::kTssCount + gpu::kTssColorOp) * 4, kDisable);
        W32(kTextureState + (gpu::kTssCount + gpu::kTssAlphaOp) * 4, kDisable);
        state_.ps = nullptr;
        state_.vs = nullptr;
        state_.vs_handle = kScreenColorTexture;
        state_.textures = {g_texture, 0, 0, 0};
        state_.scissor_count = 0;
    }
    ~FlatState() {
        std::memcpy(HostPtr(kRenderState), render_.data(), sizeof(render_));
        std::memcpy(HostPtr(kTextureState), texture_.data(), sizeof(texture_));
        state_ = kept_;
        gpu::MarkAllSimple();
    }
    // The console has one pair of factors for colour and alpha, and what is already covered must stay so under
    // something half transparent: each takes a draw of its own
    void Write(bool colors) {
        constexpr uint32_t kRgb = 0x010101, kAlpha = 0x01000000;
        constexpr uint32_t kOne = 1, kSrcAlpha = 0x302, kInvSrcAlpha = 0x303;
        state_.simple[gpu::kMColorWriteEnable / 4] = colors ? kRgb : kAlpha;
        state_.simple[gpu::kMSrcBlend / 4] = colors ? kSrcAlpha : kOne;
        state_.simple[gpu::kMDestBlend / 4] = kInvSrcAlpha;
        gpu::MarkAllSimple();
    }
    FlatState(const FlatState&) = delete;
    FlatState& operator=(const FlatState&) = delete;

private:
    gpu::State& state_;
    static inline gpu::State kept_;  // too large for the stack
    std::array<uint32_t, gpu::kRsMax> render_;
    std::array<uint32_t, 4 * gpu::kTssCount> texture_;
};

// size: what the list was laid out on, spread over the whole texture
void DrawList(X86Context& ctx, const ImDrawList& list, ImVec2 size) {
    auto vertices = uint32_t(list.VtxBuffer.Size), indices = uint32_t(list.IdxBuffer.Size);
    if (!g_texture || !indices || vertices > kMostVertices || indices > kMostIndices) return;
    auto* to = static_cast<Vertex*>(HostPtr(g_vertices));
    ImVec2 scale(kTextureSize / size.x, kTextureSize / size.y);
    for (const ImDrawVert& v : list.VtxBuffer)
        *to++ = {v.pos.x * scale.x,         v.pos.y * scale.y,        0, 1, Argb(v.col),
                 v.uv.x * g_texture_size.x, v.uv.y * g_texture_size.y};
    static_assert(sizeof(ImDrawIdx) == 2);
    std::memcpy(HostPtr(g_indices), list.IdxBuffer.Data, size_t(indices) * 2);
    std::lock_guard lock(d3d::Lock());
    FlatState state;
    CallGuest(ctx, kClear, {0, 0, kClearColor, 0, 0, 0});  // the game's list and title go, and nothing is covered
    for (bool colors : {true, false}) {
        state.Write(colors);
        CallGuest(ctx, kDrawIndexedUp, {kTriangles, indices, g_indices, g_vertices, uint32_t(sizeof(Vertex))});
    }
}

// ImGui's drawing tools apart from its frames, which are the render thread's
ImDrawList& OwnList() {
    static ImDrawListSharedData shared;
    static ImDrawList list(&shared);
    const ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    shared.TexUvWhitePixel = atlas->TexUvWhitePixel;
    shared.TexUvLines = atlas->TexUvLines;
    shared.CurveTessellationTol = 1.25f;
    shared.SetCircleTessellationMaxError(0.3f);
    shared.ClipRectFullscreen = {-8192, -8192, 8192, 8192};
    shared.InitialFlags = ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;
    list._ResetForNewFrame();
    list.PushClipRectFullScreen();
    return list;
}

Point Corner(int i) {
    Point p;
    std::memcpy(p.data(), HostPtr(R32(R32(kWall) + kCorners) + uint32_t(i) * 12), sizeof(p));
    return p;
}

float Between(const Point& a, const Point& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// the wall's corners in the window, by the transforms of the draw just made
Quad Seen() {
    constexpr size_t kView = 2, kProjection = 3, kWorld = 256;  // as gpu::State keeps them
    const auto& transforms = d3d::State().transforms;
    float shape = app::FrameAspect();
    ImVec2 window = ImGui::GetIO().DisplaySize;
    ImVec2 picture(std::min(window.x, window.y * shape), 0);
    picture.y = picture.x / shape;
    Quad seen;
    for (int i = 0; i < 4; i++) {
        Point corner = Corner(i);
        std::array<float, 4> p{corner[0], corner[1], corner[2], 1};
        for (size_t m : {kWorld, kView, kProjection}) {
            std::array<float, 4> q{};
            for (size_t row = 0; row < 4; row++)
                for (size_t col = 0; col < 4; col++) q[col] += p[row] * transforms[m][row * 4 + col];
            p = q;
        }
        seen[size_t(i)] = {window.x / 2 + p[0] / p[3] * picture.x / 2, window.y / 2 - p[1] / p[3] * picture.y / 2};
    }
    return seen;
}

void SetBlending(uint32_t mode) {
    W32(kBlending, mode);
    uint32_t others = R32(kChangedStates) & ~kBlendingChanged;
    W32(kChangedStates, others | (R32(kBlendingSet) == mode ? 0 : kBlendingChanged));
}

bool g_ours = false;  // the texture being drawn on the wall is
Quad g_seen{};        // its corners, in the frame before

}  // namespace

namespace menu_wall {

void LoadTexture() {
    constexpr uint32_t kLinearArgb = 0x12, kOneLevel = 1 << 16, kTwoDimensions = 2 << 4, kColorBorder = 1 << 3;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    auto w = uint32_t(width), h = uint32_t(height);
    uint32_t data = Allocate(w * h * 4);
    g_vertices = Allocate(kMostVertices * sizeof(Vertex));
    g_indices = Allocate(kMostIndices * 2);
    if (!data || !g_vertices || !g_indices) return;
    auto* to = static_cast<uint32_t*>(HostPtr(data));
    for (uint32_t i = 0; i < w * h; i++) to[i] = Argb(reinterpret_cast<const ImU32*>(pixels)[i]);
    // a D3DTexture; pitch in units of 64 bytes, and a linear texture is addressed in pixels
    g_texture = mem::AllocSystem(20);
    W32(g_texture, 0x00040001);
    W32(g_texture + 4, mem::PhysicalFromVirtual(data));
    W32(g_texture + 8, 0);
    W32(g_texture + 12, kOneLevel | kLinearArgb << 8 | kTwoDimensions | kColorBorder | 1);
    W32(g_texture + 16, (w - 1) | (h - 1) << 12 | (w * 4 / 64 - 1) << 24);
    g_texture_size = {float(w), float(h)};
}

void MoveCloser(X86Context& ctx) {
    constexpr float kHalfHeight = 0.708f;  // of the menu camera's picture, a unit ahead of it
    constexpr float kRoom = 1.03f;
    Point top_left = Corner(0), low_left = Corner(1), top_right = Corner(2), low_right = Corner(3);
    float height = Between(top_left, low_left), distance = height * kRoom / 2 / kHalfHeight;
    ctx.esp -= 24;
    uint32_t position = ctx.esp, look_at = ctx.esp + 12;
    // the wall stands upright: ahead of it is across its width, on the ground
    float across_x = top_right[0] - top_left[0], across_z = top_right[2] - top_left[2];
    float width = std::hypot(across_x, across_z);
    Point ahead{-across_z / width, 0, across_x / width};
    for (size_t i = 0; i < 3; i++) {
        float middle = (top_left[i] + low_right[i]) / 2;
        G<float>(look_at + uint32_t(i) * 4) = middle;
        G<float>(position + uint32_t(i) * 4) = middle + ahead[i] * distance;
    }
    menus::ThisCall(ctx, kFly, R32(menus::kFlash), {position, look_at});
    ctx.esp += 24;
}

ImVec2 OnWall(ImVec2 point) {
    ImVec2 part = OnRectangle(g_seen, point);
    return {kEdge + part.x * (1 - 2 * kEdge), kEdge + part.y * (1 - 2 * kEdge)};
}

bool IsTexture(uint32_t data) { return data && data == g_color; }

float TargetScale(uint32_t data, uint32_t guest_height, float scale) {
    if (!IsTexture(data) && (!data || data != g_depth)) return scale;
    // The texture is made smaller on its way to the picture, and at a slant: with two of its pixels for one of the
    // picture's, up close, the filter takes in all of them and small texts stay sharp
    constexpr float kFiner = 1.85f, kMostPixels = 4096;
    if (!fine_letters::g_on) return scale;
    return std::max(scale, std::min(scale * kFiner, kMostPixels / float(guest_height)));
}

}  // namespace menu_wall

// the wall is made, thiscall(): itself
X86_EXTERN_FUNC(__imp__sub_0005E770);
X86_FUNC(sub_0005E770) {
    __imp__sub_0005E770(ctx, base);
    g_color = R32(R32(ctx.eax) + kSurfaceData);
    g_depth = R32(R32(ctx.eax + 4) + kSurfaceData);
}

// the wall goes, thiscall(): its memory may be another target's next
X86_EXTERN_FUNC(__imp__sub_0005E8A0);
X86_FUNC(sub_0005E8A0) {
    g_color = g_depth = 0;
    __imp__sub_0005E8A0(ctx, base);
}

// before the wall is drawn (0x5E340), which has just chosen its blending
void CoverWall(X86Context&, uint8_t*) {
    if (g_ours) SetBlending(kCovering);
}

// the menu's texture is complete: the wall is drawn with it, thiscall() on [kWall]
X86_EXTERN_FUNC(__imp__sub_0005E340);
X86_FUNC(sub_0005E340) {
    g_ours = controls_screen::OnWall();
    if (g_ours) {
        Point corner = Corner(0);
        float shape = Between(corner, Corner(2)) / Between(corner, Corner(1));
        ImVec2 size(kTextureSize * kDetail * shape, kTextureSize * kDetail);
        ImDrawList& list = OwnList();
        controls_screen::DrawOnWall(&list, size);
        DrawList(ctx, list, size);
    }
    __imp__sub_0005E340(ctx, base);
    g_seen = Seen();
    if (!g_ours) return;
    SetBlending(kAddition);
    controls_screen::PlaceOnWall(g_seen, kEdge);
}
