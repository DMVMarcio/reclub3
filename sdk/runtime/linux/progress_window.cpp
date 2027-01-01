#include "linux/progress_window.h"

#include <gdiplus.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>

#include "core/log.h"

void Video();  // linux/window.cpp

struct ProgressWindow::State {
    SDL_Window* window = nullptr;
};

ProgressWindow::ProgressWindow(const std::filesystem::path& title) : state_(std::make_unique<State>()) {
    constexpr int kWidth = 460, kHeight = 120;
    Video();
    state_->window = SDL_CreateWindow(title.c_str(), kWidth, kHeight, SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!state_->window) LOGR("window: %s", SDL_GetError());
}

ProgressWindow::~ProgressWindow() {
    if (state_->window) SDL_DestroyWindow(state_->window);
}

bool ProgressWindow::Show(const std::wstring& line, float part) {
    SDL_Window* window = state_->window;
    if (!window) return true;
    SDL_PumpEvents();
    SDL_Event event;
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_WINDOW_FIRST, SDL_EVENT_WINDOW_LAST) > 0)
        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return false;
    SDL_Surface* surface = SDL_GetWindowSurface(window);
    if (!surface) return true;
    using namespace Gdiplus;
    Bitmap picture(surface->w, surface->h, PixelFormat32bppARGB);
    Graphics to(&picture);
    const float unit = float(surface->h) / 120, wide = float(surface->w) / unit;
    to.ScaleTransform(unit, unit);
    const SolidBrush back(Color(255, 16, 16, 20)), ink(Color(255, 240, 240, 240)), made(Color(255, 245, 180, 30)),
        left(Color(255, 52, 52, 60));
    to.FillRectangle(&back, 0, 0, wide, 120);
    const FontFamily family(L"");
    GraphicsPath text;
    text.AddString(line.c_str(), INT(line.size()), &family, FontStyleRegular, 18, PointF(0, 32), nullptr);
    RectF box;
    text.GetBounds(&box);
    const float fit = std::min(1.0f, (wide - 48) / box.Width);
    const Matrix place(fit, 0, 0, fit, (wide - box.Width * fit) / 2 - box.X * fit, 0);
    text.Transform(&place);
    to.FillPath(&ink, &text);
    to.FillRectangle(&left, 24, 88, wide - 48, 5);
    to.FillRectangle(&made, 24, 88, (wide - 48) * std::clamp(part, 0.0f, 1.0f), 5);
    SDL_Surface* from = SDL_CreateSurfaceFrom(picture.w_, picture.h_, SDL_PIXELFORMAT_ARGB8888, picture.pixels_.data(), picture.w_ * 4);
    if (from) SDL_BlitSurface(from, nullptr, surface, nullptr);
    if (from) SDL_DestroySurface(from);
    SDL_UpdateWindowSurface(window);
    return true;
}
