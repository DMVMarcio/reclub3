// A picture wider than 16:9. The game knows two sizes, 640x480 and 720x480, and works everything out of the width: how
// far the camera sees to the sides, what is left out of the view, where the HUD's parts go. So it is given a third one,
// as wide as the screen, with the pixels of the 16:9 one.
//
// Its Flash movies and the screens laid out for 720x480 keep their shape in the middle of it. What reaches a side of
// the console's picture there, as the bars and backgrounds do, goes on to the side of this one.
#include "game/wide_picture.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <utility>

#include "common/picture_shape.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// the modes, by {width | height << 16, two flags, shape, whether the television has it}, the best last
constexpr uint32_t kModes = 0x4B4D80, kModeCount = 4, kModeSize = 0x10, kModeShape = 8;
constexpr uint32_t kWidth = 0x4B4D60;
constexpr uint32_t kConsoleWidth = 720, kConsoleHeight = 480;

constexpr uint32_t kClear = 0x4156A0;      // D3DDevice_Clear
constexpr uint32_t kMakeSpace = 0x416850;  // D3DDevice_MakeSpace, stdcall()
constexpr uint32_t kClearColor = 0xF0;

uint32_t g_width = kConsoleWidth;
uint32_t Side() { return (g_width - kConsoleWidth) / 2; }  // left and right of the middle

// what the thread is drawing: the loading screens have one of their own
thread_local bool g_middle = false;   // a screen laid out for 720x480, which reads that width
thread_local bool g_map = false;      // the large map, placed for 720x480 before it is drawn
thread_local bool g_movie = false;    // a movie, spread over the whole width
thread_local bool g_loading = false;  // a loading screen: a picture, nothing of it goes on to the sides
std::atomic<int> g_loading_threads{0};
thread_local bool g_clipped = false;
thread_local std::pair<float, float> g_projection;  // across, of the draw it was changed for

// The game writes its texts as commands of the graphics chip, which the runtime reads, and so draws, at some later call
// of Direct3D. This one does nothing else.
void ReadPushed(X86Context& ctx) { CallGuest(ctx, kMakeSpace, {}); }

struct Middle {
    explicit Middle(X86Context& c) : ctx(c), on(picture_shape::Wider() && !g_middle && R32(kWidth) == g_width) {
        if (!on) return;
        ReadPushed(ctx);
        g_middle = true;
        W32(kWidth, kConsoleWidth);
    }
    ~Middle() {
        if (!on) return;
        ReadPushed(ctx);
        g_middle = false;
        W32(kWidth, g_width);
    }
    X86Context& ctx;
    bool on;
};

struct Point {
    float across, down;
};

// Moves a shape from the console's picture to the middle of ours. What reaches a side of that one goes on to the side of
// ours if it arrives there level, as bars and backgrounds do; a frame that bends away ends there. What waits out of the
// picture, to slide in, stays out.
void Move(std::vector<Point>& shape) {
    constexpr float kLeft = 0, kRight = float(kConsoleWidth), kEdge = 1;
    constexpr float kLetter = 40;  // nothing up to this wide is drawn longer
    constexpr float kLevel = 0.1f, kBar = 48;
    float side = float(Side());
    auto beyond = [&](const Point& p) { return p.across <= kLeft + kEdge ? -1 : p.across >= kRight - kEdge ? 1 : 0; };
    auto [first, last] = std::minmax_element(shape.begin(), shape.end(),
                                             [](const Point& a, const Point& b) { return a.across < b.across; });
    float from = first->across, to = last->across;
    bool out = to <= kLeft || from >= kRight;
    if (g_loading || out || to - from <= kLetter) {
        float by = g_loading || !out ? side : to <= kLeft ? 0 : 2 * side;
        for (Point& p : shape) p.across += by;
        return;
    }
    static thread_local std::vector<Point> was;
    was = shape;
    for (Point& p : shape) {
        int edge = beyond(p);
        bool level =
            edge && std::any_of(was.begin(), was.end(), [&](const Point& q) {
                return std::abs(q.down - p.down) < kLevel && std::abs(q.across - p.across) > kBar && beyond(q) != edge;
            });
        p.across = level ? p.across + side + float(edge) * side : std::clamp(p.across, kLeft, kRight) + side;
    }
}

}  // namespace

// Picks the mode and fills D3DPRESENT_PARAMETERS with it: cdecl()
X86_EXTERN_FUNC(__imp__sub_002D2290);
X86_FUNC(sub_002D2290) {
    picture_shape::Fix();
    if (picture_shape::Wider()) {
        constexpr float kPixel = 16.0f / 9.0f * kConsoleHeight / kConsoleWidth;
        constexpr float kStep = 16;  // the console's surfaces are 64 bytes apart
        g_width = uint32_t(std::lround(kConsoleHeight * picture_shape::Get() / kPixel / kStep) * kStep);
        for (uint32_t i = 0, mode = kModes; i < kModeCount; i++, mode += kModeSize) {
            if (G<uint16_t>(mode) != kConsoleWidth) continue;
            G<uint16_t>(mode) = uint16_t(g_width);
            G<float>(mode + kModeShape) = picture_shape::Get();
        }
    }
    __imp__sub_002D2290(ctx, base);
}

// Hook at each branch by the width being 720, the layout for 16:9
bool WideLayout(X86Context&, uint8_t*) { return g_middle || R32(kWidth) == g_width; }

// Whether the layout is the one for 16:9: cdecl()
X86_FUNC(sub_000B8770) {
    ctx.eax = WideLayout(ctx, base);
    ctx.esp += 4;
}

// A viewport's rectangle: thiscall(x, y, width, height, near, far), cut to the screen
X86_EXTERN_FUNC(__imp__sub_002D4F10);
X86_FUNC(sub_002D4F10) {
    if (!g_middle && !g_map) return __imp__sub_002D4F10(ctx, base);
    uint32_t x = ctx.esp + 4, width = ctx.esp + 12, screen = R32(kWidth);
    if (!R32(x) && R32(width) == kConsoleWidth) W32(width, g_width);
    // one put back is as wide already
    if (R32(width) != g_width) W32(x, R32(x) + Side());
    W32(kWidth, g_width);
    __imp__sub_002D4F10(ctx, base);
    W32(kWidth, screen);
}

// The large map takes one of its sizes: thiscall()
X86_EXTERN_FUNC(__imp__sub_000BD810);
X86_FUNC(sub_000BD810) {
    g_map = picture_shape::Wider();
    __imp__sub_000BD810(ctx, base);
    g_map = false;
}

#define IN_THE_MIDDLE(name)             \
    X86_EXTERN_FUNC(__imp__sub_##name); \
    X86_FUNC(sub_##name) {              \
        Middle middle(ctx);             \
        __imp__sub_##name(ctx, base);   \
    }
IN_THE_MIDDLE(00154B20)  // the menus over the game, and its map
IN_THE_MIDDLE(000AFA30)  // the open map
IN_THE_MIDDLE(00144E60)  // the garage
IN_THE_MIDDLE(00135B90)  // the race editor

// A movie over the whole picture: thiscall(1)
X86_EXTERN_FUNC(__imp__sub_00139730);
X86_FUNC(sub_00139730) {
    bool wider = picture_shape::Wider();
    if (wider) ReadPushed(ctx);
    g_movie = wider;
    if (g_movie && g_loading) CallGuest(ctx, kClear, {0, 0, kClearColor, 0, 0, 0});
    __imp__sub_00139730(ctx, base);
    if (g_movie) ReadPushed(ctx);
    g_movie = false;
}

// The loading screens: thiscall()
X86_EXTERN_FUNC(__imp__sub_0001B9D0);
X86_FUNC(sub_0001B9D0) {
    g_loading = true;
    g_loading_threads.fetch_add(1, std::memory_order_relaxed);
    __imp__sub_0001B9D0(ctx, base);
    g_loading_threads.fetch_sub(1, std::memory_order_relaxed);
    g_loading = false;
}

namespace wide_picture {

bool Loading() { return g_loading_threads.load(std::memory_order_relaxed) > 0; }

constexpr size_t kProjection = 3;  // of the state's transforms

void Draw(gpu::State& state, std::vector<uint32_t>* vertices, uint32_t stride) {
    constexpr uint32_t kPosition = 0xE, kOnScreen = 4;  // of an FVF: D3DFVF_XYZRHW
    constexpr size_t kWorld = 256;
    if (!(g_movie || g_middle)) return;
    // the runtime gives the game's texts a shader without a program, for the layout of their vertices alone
    if (state.vs_handle & 1 && state.vs && !state.vs->program.empty()) return;
    const gpu::Viewport& view = state.viewport;
    if (view.w != g_width) return;  // one of the middle's, already moved, or a texture's
    if (g_movie && g_loading && !state.scissor_count) {
        g_clipped = true;
        state.scissor_count = 1;
        std::array<uint32_t, 4> middle = {Side(), 0, Side() + kConsoleWidth, kConsoleHeight};
        std::copy(middle.begin(), middle.end(), state.scissors.begin());
    }
    static thread_local std::vector<Point> shape;
    shape.clear();
    auto number = [&](size_t i) -> float& { return reinterpret_cast<float&>((*vertices)[i]); };
    size_t step = stride / 4;
    if ((state.vs_handle & kPosition) == kOnScreen) {
        if (!vertices) return;
        for (size_t i = 0; i < vertices->size(); i += step) shape.push_back({number(i), number(i + 1)});
        if (!shape.empty()) Move(shape);
        for (size_t i = 0; i < shape.size(); i++) number(i * step) = shape[i].across;
        return;
    }
    const auto& world = state.transforms[kWorld];
    auto& projection = state.transforms[kProjection];
    float a = world[0], b = world[1], c = world[4], d = world[5], det = a * d - b * c;
    bool flat = projection[11] == 0;
    if (!flat || det == 0 || projection[0] == 0) return;
    float half = float(view.w) / 2;
    float shrink = g_movie ? float(kConsoleWidth) / float(g_width) : 1;
    if (!vertices) {
        g_projection = {projection[0], projection[12]};
        projection[0] *= shrink;
        projection[12] = g_movie ? projection[12] * shrink : projection[12] + float(Side()) / half;
        return;
    }
    for (size_t i = 0; i < vertices->size(); i += step) {
        float x = number(i), y = number(i + 1);
        float at = ((x * a + y * c + world[12]) * projection[0] + projection[12] + 1) * half;
        shape.push_back({at * shrink, x * b + y * d});
    }
    if (!shape.empty()) Move(shape);
    for (size_t i = 0; i < shape.size(); i++) {
        float &x = number(i * step), &y = number(i * step + 1);
        // from the screen's pixels back to the shape's own
        float across = ((shape[i].across / half - 1) - projection[12]) / projection[0] - world[12];
        float down = shape[i].down;
        x = (across * d - down * c) / det;
        y = (down * a - across * b) / det;
    }
}

void Drawn(gpu::State& state) {
    if (std::exchange(g_clipped, false)) state.scissor_count = 0;
    if (g_projection.first == 0) return;
    state.transforms[kProjection][0] = g_projection.first;
    state.transforms[kProjection][12] = g_projection.second;
    g_projection = {};
}

}  // namespace wide_picture
