#include "menu/overlay.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/upscaling.h"
#include "common/usage.h"
#include "common/utf8.h"
#include "menu/fonts.h"
#include "menu/menu_text.h"
#include "menu/option_help.h"
#include "menu/option_list.h"

namespace overlay {

namespace {

// the launcher's colours (src/launcher/ui.h)
constexpr ImU32 kAmber = IM_COL32(250, 163, 33, 255), kRed = IM_COL32(150, 14, 12, 255);
constexpr ImU32 kText = IM_COL32(242, 242, 240, 255), kDim = IM_COL32(242, 242, 240, 150);
constexpr ImU32 kAlert = IM_COL32(235, 68, 56, 255);
constexpr ImU32 kPanel = IM_COL32(8, 8, 9, 214), kLine = IM_COL32(255, 255, 255, 26);

ImFont *g_words = nullptr, *g_strong = nullptr, *g_numbers = nullptr;

// a pixel of the sizes below, in a window this high
float Unit(float height) { return std::max(height / 900, 0.7f); }

// The lengths of the last frames, in milliseconds. It counts by itself, for the runtime's figure is a mean
class Frames {
public:
    void Add() {
        auto now = std::chrono::steady_clock::now();
        float took = std::chrono::duration<float, std::milli>(now - last_).count();
        last_ = now;
        if (took > kPause) return;  // loading, or the window was away
        lengths_[next_++ % kKept] = took;
        since_ += took;
        if (since_ < kRenew) return;
        since_ = 0;
        size_t count = std::min(next_, kKept);
        std::vector<float> all(lengths_.begin(), lengths_.begin() + ptrdiff_t(count));
        std::ranges::sort(all);
        // the rate over the last second or so, and what the slowest hundredth of the frames would give
        float sum = 0;
        size_t recent = 0;
        while (recent < count && sum < kRenew * 2) sum += At(recent++);
        mean_ = sum / float(std::max<size_t>(recent, 1));
        slow_ = all[size_t(float(count - 1) * 0.99f)];
    }
    float At(size_t back) const { return lengths_[(next_ - 1 - back) % kKept]; }
    size_t Count() const { return std::min(next_, kKept); }
    float Mean() const { return mean_; }
    float Slow() const { return slow_; }

private:
    static constexpr size_t kKept = 600;
    static constexpr float kPause = 1000, kRenew = 400;
    std::array<float, kKept> lengths_{};
    size_t next_ = 0;
    std::chrono::steady_clock::time_point last_{};
    float since_ = 0, mean_ = 0, slow_ = 0;
};
Frames g_frames;

std::string Format(const char* format, auto... values) {
    char text[96];
    std::snprintf(text, sizeof(text), format, values...);
    return text;
}

std::string Rate(float length) { return length > 0 ? Format("%.0f", 1000 / length) : "-"; }

std::string Word(const std::string& text) { return utf8::From(menu_text::Translate(text)); }

float Width(ImFont* font, float size, const std::string& text) {
    return font->CalcTextSizeA(size, 1e9f, 0, text.c_str()).x;
}

using Rows = std::vector<std::pair<std::string, std::string>>;

Rows Details() {
    Rows rows;
    auto add = [&](const char* label, std::string value) { rows.emplace_back(Word(label), std::move(value)); };
    add("FRAME TIME", Format("%.1f ms", g_frames.Mean()));
    add("LOWEST 1%", Rate(g_frames.Slow()) + " FPS");
    const app::Mode out = app::CachedOutput();
    add("RESOLUTION", Format("%u x %u", out.width, out.height));
    const uint32_t method = upscaling::Usable();
    float part = float(app::Get().render_percent) / 100;
    if (method != upscaling::kOff) {
        constexpr const char* kNames[] = {"", "FSR 1", "FSR 3", "DLSS"};
        size_t quality = std::min(size_t(upscaling::g_quality), std::size(upscaling::kQualities) - 1);
        part *= upscaling::kFractions[quality];
        add("RENDER RESOLUTION", Format("%.0f%%", part * 100));
        add("UPSCALING", std::string(kNames[method]) + " " + Word(upscaling::kQualities[quality]));
    } else {
        add("RENDER RESOLUTION", Format("%.0f%%", part * 100));
    }
    add("RENDERER", app::RendererName(app::Get().renderer));
    const usage::Reading u = usage::Get();
    if (!u.card.empty()) add("GRAPHICS CARD", u.card);
    if (u.graphics >= 0) add("GPU USAGE", Format("%.0f%%", u.graphics));
    if (u.memory_all > 0) add("VIDEO MEMORY", Format("%.1f / %.1f GB", u.memory, u.memory_all));
    if (u.processor >= 0) add("CPU USAGE", Format("%.0f%%", u.processor));
    return rows;
}

struct Verdict {
    const char* title;  // as menu_text knows them
    const char* hint;
    ImU32 colour;
};

Verdict Judge(const usage::Reading& u) {
    constexpr ImU32 kGreen = IM_COL32(107, 219, 120, 255);
    if (u.memory_all > 0 && u.memory >= u.memory_all * 0.92f) return {"VIDEO MEMORY FULL", "TO FREE MEMORY", kAlert};
    if (u.graphics >= 92) return {"LIMIT GRAPHICS CARD", "TO EASE GRAPHICS CARD", kAmber};
    if (u.processor >= 88) return {"LIMIT PROCESSOR", "TO EASE PROCESSOR", kAmber};
    if (g_frames.Slow() > g_frames.Mean() * 1.8f && g_frames.Slow() > 25)
        return {"UNEVEN FRAMES", "WHY UNEVEN FRAMES", kAmber};
    return {"NO LIMIT", "PANEL HINT", kGreen};
}

// The options in use that cost the graphics card the most, by what option_help tells of each: not measured here
struct Heavy {
    std::string name, value;
    int cost;
};
std::vector<Heavy> HeavyOptions() {
    using option_list::Page;
    constexpr int kFromCost = 2;
    constexpr size_t kMost = 8;
    std::vector<Heavy> all;
    for (Page page : {Page::Graphics, Page::Light, Page::Colour, Page::Surfaces, Page::Rays, Page::Effects,
                      Page::Weather, Page::Lens}) {
        for (const option_list::Option& option : option_list::List(page)) {
            const int cost = option_help::About(option.label).cost;
            if (cost < kFromCost || option.value == "OFF") continue;
            // a percentage costs beyond the game's own 100
            if (option.value.find('%') != option.value.npos && std::atoi(option.value.c_str()) <= 100) continue;
            all.push_back({Word(option.label), option.OnOff() ? "" : Word(option.value), cost});
        }
    }
    std::ranges::stable_sort(all, std::ranges::greater{}, &Heavy::cost);
    if (all.size() > kMost) all.resize(kMost);
    return all;
}

// the red bar with the rate; returns its height
float Head(ImDrawList* list, ImVec2 at, float width, float unit) {
    const float high = 34 * unit, big = 30 * unit, tiny = 15 * unit;
    list->AddRectFilled(at, {at.x + width, at.y + high}, kPanel);
    list->AddRectFilled(at, {at.x + 5 * unit, at.y + high}, kRed);
    const std::string rate = Rate(g_frames.Mean());
    float x = at.x + 15 * unit, wide = Width(g_numbers, big, rate);
    list->AddText(g_numbers, big, {x, at.y + (high - big) / 2}, kAmber, rate.c_str());
    list->AddText(g_strong, tiny, {x + wide + 6 * unit, at.y + high / 2 - tiny * 0.42f}, kText, "FPS");
    return high;
}

// the last frames as a line, twice the mean at the top
void Graph(ImDrawList* list, ImVec2 from, ImVec2 to, float unit) {
    const float top = std::max(g_frames.Mean() * 2, 1.0f), step = 1.5f * unit;
    float middle = (from.y + to.y) / 2;
    list->AddLine({from.x, middle}, {to.x, middle}, kLine, 1);
    std::vector<ImVec2> line;
    for (size_t i = 0; i < g_frames.Count() && to.x - float(i) * step >= from.x; i++)
        line.push_back({to.x - float(i) * step, to.y - (to.y - from.y) * std::min(g_frames.At(i) / top, 1.0f)});
    list->AddPolyline(line.data(), int(line.size()), kAmber, 0, 1.4f * unit);
}

void DrawProfiler(ImDrawList* list, ImVec2 at, float unit) {
    const float size = 14.5f * unit, fine = 12.5f * unit, pad = 15 * unit, width = 370 * unit;
    const float row = 22 * unit, graph = 40 * unit, card = 48 * unit;
    const usage::Reading u = usage::Get();
    const Verdict verdict = Judge(u);
    static std::vector<Heavy> heavy;
    static double renewed = -1;
    if (const double now = ImGui::GetTime(); renewed < 0 || now - renewed > 0.5) heavy = HeavyOptions(), renewed = now;

    at.y += Head(list, at, width, unit);
    const float listed = heavy.empty() ? 0 : float(heavy.size()) * row + 30 * unit;
    const ImVec2 to{at.x + width, at.y + graph + card + 50 * unit + listed};
    list->AddRectFilled(at, to, kPanel);
    list->AddLine(at, {to.x, at.y}, kLine, 1);
    Graph(list, {at.x + pad, at.y + 8 * unit}, {to.x - pad, at.y + 8 * unit + graph}, unit);

    float y = at.y + graph + 16 * unit;
    list->AddRectFilled({at.x + pad, y}, {to.x - pad, y + card}, IM_COL32(255, 255, 255, 14), 5 * unit);
    list->AddRectFilled({at.x + pad, y}, {at.x + pad + 4 * unit, y + card}, verdict.colour, 2 * unit);
    list->AddText(g_strong, size, {at.x + pad + 12 * unit, y + 6 * unit}, verdict.colour, Word(verdict.title).c_str());
    list->AddText(g_words, fine, {at.x + pad + 12 * unit, y + 26 * unit}, kDim, Word(verdict.hint).c_str());
    y += card + 8 * unit;

    std::string figures = Format("%.1f ms  |  1%%: %s FPS", g_frames.Mean(), Rate(g_frames.Slow()).c_str());
    if (u.graphics >= 0) figures += Format("  |  GPU %.0f%%", u.graphics);
    if (u.processor >= 0) figures += Format("  |  CPU %.0f%%", u.processor);
    list->AddText(g_words, fine, {at.x + pad, y}, kText, figures.c_str());
    if (heavy.empty()) return;

    y += 24 * unit;
    list->AddLine({at.x + pad, y}, {to.x - pad, y}, kLine, 1);
    y += 8 * unit;
    list->AddText(g_strong, fine, {at.x + pad, y}, kAmber, Word("HEAVIEST OPTIONS").c_str());
    y += 20 * unit;
    for (const Heavy& option : heavy) {
        list->AddText(g_words, size, {at.x + pad, y}, kText, option.name.c_str());
        if (!option.value.empty())
            list->AddText(g_words, fine, {at.x + pad + Width(g_words, size, option.name) + 8 * unit, y + 1.5f * unit},
                          kDim, option.value.c_str());
        const std::string cost = option_help::CostName(option.cost);
        list->AddText(g_strong, fine, {to.x - pad - Width(g_strong, fine, cost), y + 1.5f * unit},
                      option.cost >= option_help::kCosts - 1 ? kAlert : kAmber, cost.c_str());
        y += row;
    }
}

std::atomic<const char*> g_told = nullptr;
std::atomic<int64_t> g_told_at = 0;

void Note() {
    using Clock = std::chrono::steady_clock;
    constexpr float kStays = 1.6f, kGoes = 0.35f;  // seconds
    const char* told = g_told;
    if (!told || !g_strong) return;
    const float since =
        std::chrono::duration<float>(Clock::now().time_since_epoch() - Clock::duration(g_told_at)).count();
    const float left = std::clamp((kStays + kGoes - since) / kGoes, 0.0f, 1.0f);
    if (left <= 0) return;
    const ImVec2 all = ImGui::GetIO().DisplaySize;
    const float unit = Unit(all.y), size = 18 * unit, high = 38 * unit;
    const std::string text = Word(told);
    const float wide = Width(g_strong, size, text) + 36 * unit;
    const ImVec2 at{(all.x - wide) / 2, 28 * unit};
    auto faded = [&](ImU32 colour) {
        const ImU32 alpha = ImU32(float(colour >> IM_COL32_A_SHIFT & 0xFF) * left);
        return (colour & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
    };
    ImDrawList* list = ImGui::GetForegroundDrawList();
    list->AddRectFilled(at, {at.x + wide, at.y + high}, faded(kPanel));
    list->AddRectFilled(at, {at.x + 4 * unit, at.y + high}, faded(kRed));
    list->AddText(g_strong, size, {at.x + 18 * unit, at.y + (high - size) / 2}, faded(kText), text.c_str());
}

}  // namespace

void LoadFonts() {
    const float unit = Unit(float(app::CachedOutput().height));
    static const ImWchar kLetters[] = {0x20, 0xFF, 0x2013, 0x2026, 0};
    static const ImWchar kDigits[] = {0x2D, 0x39, 0};
    auto add = [&](std::span<const unsigned char> data, float size, const ImWchar* letters) {
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data.data()), int(data.size()),
                                                          std::round(size * unit), &config, letters);
    };
    g_words = add(fonts::Medium(), 15, kLetters);
    g_strong = add(fonts::SemiBold(), 15, kLetters);
    g_numbers = add(fonts::CondensedBoldItalic(), 30, kDigits);
}

bool Message(uint32_t msg, uintptr_t wp, intptr_t lp) {
    constexpr intptr_t kHeld = 1 << 30;  // the key was down already
    if (msg != WM_KEYDOWN || wp != VK_F9) return false;
    if (lp & kHeld) return true;
    g_level = g_level + 1 < kLevels ? g_level + 1 : uint32_t(kOff);
    app::Save();
    return true;
}

void Tell(const char* text) {
    g_told = text;
    g_told_at = std::chrono::steady_clock::now().time_since_epoch().count();
}

void Draw() {
    g_frames.Add();
    Note();
    if (g_level == kOff || g_level >= kLevels || !g_numbers || !g_frames.Mean()) return;
    ImDrawList* list = ImGui::GetForegroundDrawList();
    const float unit = Unit(ImGui::GetIO().DisplaySize.y), size = 15 * unit;
    ImVec2 at{16 * unit, 16 * unit};
    if (g_level == kFps) {
        Head(list, at, 25 * unit + Width(g_numbers, 30 * unit, Rate(g_frames.Mean())) + 36 * unit, unit);
        return;
    }
    if (g_level == kProfiler) {
        DrawProfiler(list, at, unit);
        return;
    }
    const Rows rows = Details();
    constexpr float kPad = 15, kGap = 24, kRow = 21, kGraph = 44;
    float labels = 0, values = 0;
    for (const auto& [label, value] : rows) {
        labels = std::max(labels, Width(g_words, size, label));
        values = std::max(values, Width(g_strong, size, value));
    }
    const float width = labels + values + (2 * kPad + kGap) * unit;
    at.y += Head(list, at, width, unit);
    ImVec2 to{at.x + width, at.y + (kGraph + 22 + kRow * float(rows.size())) * unit};
    list->AddRectFilled(at, to, kPanel);
    list->AddLine(at, {to.x, at.y}, kLine, 1);
    Graph(list, {at.x + kPad * unit, at.y + 8 * unit}, {to.x - kPad * unit, at.y + (8 + kGraph) * unit}, unit);
    float y = at.y + (kGraph + 15) * unit;
    for (const auto& [label, value] : rows) {
        list->AddText(g_words, size, {at.x + kPad * unit, y}, kDim, label.c_str());
        list->AddText(g_strong, size, {to.x - kPad * unit - Width(g_strong, size, value), y}, kText, value.c_str());
        y += kRow * unit;
    }
}

}  // namespace overlay
