#include "common/picture_shape.h"

#include <algorithm>
#include <atomic>
#include <cmath>

#include "app/app.h"

namespace picture_shape {

namespace {

constexpr float kConsole = 16.0f / 9.0f;
constexpr float kWidest = 32.0f / 9.0f;
std::atomic<float> g_shape{0};  // 0 for the console's

constexpr float kSame = 0.01f;

// what the settings and the screen ask for now
float Wanted() {
    app::Mode screen = app::CachedOutput();
    float shape = std::min(float(screen.width) / float(std::max(screen.height, 1u)), kWidest);
    return g_ultrawide && shape > kConsole + kSame ? shape : 0;
}

}  // namespace

void Fix() { g_shape = Wanted(); }

bool Changed() { return std::abs(Wanted() - g_shape) > kSame; }

float Get() {
    if (float shape = g_shape) return shape;
    return app::Widescreen() ? kConsole : 4.0f / 3.0f;
}

bool Wider() { return g_shape != 0; }

}  // namespace picture_shape
