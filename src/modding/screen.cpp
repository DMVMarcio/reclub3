#include "modding/screen.h"

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <utility>

namespace modding::screen {

namespace {

using Clock = std::chrono::steady_clock;
constexpr size_t kMostMarks = 4000, kMostTold = 6;
constexpr auto kStays = std::chrono::seconds(12);

std::mutex g_lock;
std::vector<Mark> g_making, g_shown;
std::vector<std::pair<std::string, Clock::time_point>> g_told;
std::atomic<float> g_width{1280};
ImFont* g_font = nullptr;

}  // namespace

void Begin() { g_making.clear(); }

void Add(Mark mark) {
    if (g_making.size() < kMostMarks) g_making.push_back(std::move(mark));
}

void End() {
    std::lock_guard lock(g_lock);
    g_shown.swap(g_making);
}

void Clear() {
    std::lock_guard lock(g_lock);
    g_shown.clear();
}

void Tell(const std::string& text) {
    std::lock_guard lock(g_lock);
    std::erase_if(g_told, [&](const auto& t) { return t.first == text; });
    if (g_told.size() == kMostTold) g_told.erase(g_told.begin());
    g_told.emplace_back(text, Clock::now());
}

float Width() { return g_width; }

// Barlow's letters are about half as wide as high; the exact width is ImGui's, which the game's thread may not ask
float TextWidth(const std::string& text, float size) {
    const auto letters = std::ranges::count_if(text, [](char c) { return (c & 0xC0) != 0x80; });
    return float(letters) * size * 0.5f;
}

void LoadFont(std::span<const unsigned char> letters) {
    static const ImWchar kLetters[] = {0x20, 0xFF, 0x2013, 0x2026, 0};
    constexpr float kHigh = 40;  // pixels, enough for a headline
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    g_font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(letters.data()), int(letters.size()),
                                                        kHigh, &config, kLetters);
}

void Draw() {
    const ImVec2 window = ImGui::GetIO().DisplaySize;
    if (window.y <= 0) return;
    const float unit = window.y / 720;
    g_width = window.x / unit;
    std::lock_guard lock(g_lock);
    std::erase_if(g_told, [](const auto& t) { return Clock::now() - t.second > kStays; });
    if (g_shown.empty() && g_told.empty()) return;
    ImDrawList* list = ImGui::GetForegroundDrawList();
    ImFont* font = g_font ? g_font : ImGui::GetFont();
    for (const Mark& m : g_shown) {
        const ImVec2 at(m.x * unit, m.y * unit), to((m.x + m.w) * unit, (m.y + m.h) * unit);
        const float thick = std::max(m.size * unit, 1.0f);
        switch (m.what) {
            case Mark::kText: {
                const float size = std::clamp(m.size, 4.0f, 200.0f) * unit;
                const char *from = m.text.data(), *end = from + m.text.size();
                const float wide = m.align ? font->CalcTextSizeA(size, 1e9f, 0, from, end).x : 0;
                const ImVec2 place(at.x - wide * m.align, at.y);
                const ImU32 shade = (m.colour >> 24) * 3 / 4 << 24;
                list->AddText(font, size, {place.x + size / 16, place.y + size / 16}, shade, from, end);
                list->AddText(font, size, place, m.colour, from, end);
                break;
            }
            case Mark::kBox:
                m.filled ? list->AddRectFilled(at, to, m.colour) : list->AddRect(at, to, m.colour, 0, 0, thick);
                break;
            case Mark::kLine:
                list->AddLine(at, {m.w * unit, m.h * unit}, m.colour, thick);
                break;
            case Mark::kRound:
                m.filled ? list->AddCircleFilled(at, m.w * unit, m.colour)
                         : list->AddCircle(at, m.w * unit, m.colour, 0, thick);
                break;
        }
    }
    float y = 90 * unit;
    for (const auto& [text, when] : g_told) {
        const float size = 18 * unit, wide = std::min(window.x - 40 * unit, 900 * unit);
        const char *from = text.data(), *end = from + text.size();
        const ImVec2 took = font->CalcTextSizeA(size, 1e9f, wide, from, end);
        list->AddRectFilled({14 * unit, y - 6 * unit}, {26 * unit + took.x, y + took.y + 6 * unit},
                            IM_COL32(8, 8, 9, 220));
        list->AddText(font, size, {20 * unit, y}, IM_COL32(250, 163, 33, 255), from, end, wide);
        y += took.y + 18 * unit;
    }
}

}  // namespace modding::screen
