#include "common/picture_shape.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>

#include "app/app.h"

namespace picture_shape {

namespace {

constexpr float kConsole = 16.0f / 9.0f;
constexpr float kWidest = 32.0f / 9.0f;
std::atomic<float> g_shape{0};  // 0 for the console's

std::atomic<float> g_shown{0};  // the same

constexpr float kSame = 0.01f;
// how much narrower and wider the display and the menus may look: down to the console's own 4:3 from its 16:9
constexpr float kNarrowest = 0.75f, kStretched = 1.25f;
constexpr float kFilled = 1.1f;  // up to this much wider than the console's, stretching does without a wider picture

// the window's inside, or what the settings ask for while there is none
float WindowShape() {
    RECT inside{};
    if (GetClientRect(static_cast<HWND>(app::Window()), &inside) && inside.right > 0 && inside.bottom > 0) {
        return float(inside.right) / float(inside.bottom);
    }
    app::Mode screen = app::CachedOutput();
    return float(screen.width) / float(std::max(screen.height, 1u));
}

// what the settings and the screen ask for now
float Wanted() {
    float shape = std::min(WindowShape(), kWidest);
    return g_ultrawide && shape > kConsole * (g_fill ? kFilled : 1) + kSame ? shape : 0;
}

}  // namespace

void Fix() { g_shape = Wanted(); }

bool Changed() { return std::abs(Wanted() - g_shape) > kSame; }

float Get() {
    if (float shape = g_shape) return shape;
    return app::Widescreen() ? kConsole : 4.0f / 3.0f;
}

float Window() {
    float own = Get();
    if (!g_fill) return own;
    float most = g_ultrawide ? own * kStretched : std::max(own, kConsole);
    return std::clamp(WindowShape(), own * kNarrowest, most);
}

void Show(float shape) { g_shown = shape; }

float Shown() {
    float shape = g_shown;
    return shape != 0 ? shape : Get();
}

bool Wider() { return g_shape != 0; }

}  // namespace picture_shape
