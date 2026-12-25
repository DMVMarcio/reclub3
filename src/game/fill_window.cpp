// The game takes its picture's size once, as it starts, and works out from its shape how far a camera sees to the sides;
// up and down it always sees the same. So the window can have any shape: cameras are given it as the game puts them in
// use, and the picture is stretched back over the window. Its display and menus are stretched by as much, so past a limit
// there are bars. Loading screens and movies are pictures without a camera and keep their shape.
#include "game/fill_window.h"

#include <cmath>
#include <utility>

#include "common/picture_shape.h"
#include "game/race_cars.h"
#include "game/scene.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kWidth = 0x4B4D60, kHeight = 0x4B4D64;  // of the picture
constexpr uint32_t kPixelShape = 0x4B4E88;                 // a pixel's width for its height, float
constexpr uint32_t kSetViewport = 0x2D4F10;                // thiscall(x, y, width, height, near, far)
// a camera's shape and the viewport it was worked out from
constexpr uint32_t kShape = 0x128, kViewport = 0x160, kNear = 0x170;
constexpr float kSame = 1e-4f;

uint32_t g_width = 0;    // the picture's; menus laid out for the console's set that one for a while
float g_first = 0;       // the pixel's shape as the game set it
float g_drawn = 0;       // render thread: of the frame being drawn, 0 when it shows no city
float g_now = 0;         // the same, in this frame
bool g_changed = false;  // the pixel's shape was another one before

bool Near(float a, float b) { return std::abs(a - b) < kSame * b; }

}  // namespace

// The city and what is over it, thiscall(), once a frame
X86_EXTERN_FUNC(__imp__sub_002BD990);
X86_FUNC(sub_002BD990) {
    float& pixel = G<float>(kPixelShape);
    if (g_first == 0) g_first = pixel;
    g_width = R32(kWidth);
    float shape = picture_shape::Window();
    float now = shape * float(R32(kHeight)) / float(g_width);
    if (Near(shape, picture_shape::Get())) now = g_first;
    if (!Near(now, pixel)) g_changed = true;
    pixel = g_now = now;
    d3d::Post(scene::kShape, &shape, 1);
    race_cars::NextFrame();
    __imp__sub_002BD990(ctx, base);
}

// Puts a camera in use, cdecl(camera): one whose shape comes from the pixel's of some time ago gets it anew
X86_EXTERN_FUNC(__imp__sub_002D5380);
X86_FUNC(sub_002D5380) {
    uint32_t camera = R32(ctx.esp + 4);
    if (g_changed && camera && R32(kWidth) == g_width) {
        uint32_t view[6];
        for (uint32_t i = 0; i < 6; i++) view[i] = R32(camera + (i < 4 ? kViewport + i * 4 : kNear + (i - 4) * 4));
        float shape = float(int32_t(view[2])) / float(int32_t(view[3])) * G<float>(kPixelShape);
        if (view[2] && view[3] && !Near(G<float>(camera + kShape), shape)) {
            uint32_t ecx = std::exchange(ctx.ecx, camera);
            CallGuest(ctx, kSetViewport, {view[0], view[1], view[2], view[3], view[4], view[5]});
            ctx.ecx = ecx;
        }
    }
    __imp__sub_002D5380(ctx, base);
}

namespace fill_window {

float OwnPixel() { return g_first != 0 ? g_first : G<float>(kPixelShape); }

float Pixel() { return g_first != 0 ? g_now : G<float>(kPixelShape); }

void SetPixel(float shape) { G<float>(kPixelShape) = shape; }

void Shown(const float* values, uint32_t count) {
    if (count == 1) g_drawn = values[0];
}

void EndFrame() { picture_shape::Show(std::exchange(g_drawn, 0.0f)); }

}  // namespace fill_window
