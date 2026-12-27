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
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/draw_distance.h"
#include "common/effects.h"
#include "common/language.h"
#include "common/ray_tracing.h"
#include "common/upscaling.h"
#include "common/usage.h"
#include "common/utf8.h"
#include "menu/fonts.h"
#include "menu/menu_text.h"

namespace overlay {

namespace {

// the launcher's colours (src/launcher/ui.h)
constexpr ImU32 kAmber = IM_COL32(250, 163, 33, 255), kRed = IM_COL32(150, 14, 12, 255);
constexpr ImU32 kText = IM_COL32(242, 242, 240, 255), kDim = IM_COL32(242, 242, 240, 150);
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

struct CostItem {
    std::string name;
    const char* domain;  // "GPU" or "CPU"
    float weight;        // relative FPS cost (0..1)
};

struct Bottleneck {
    std::string title;
    std::string hint;
    ImU32 color;
};

Bottleneck Diagnose(const usage::Reading& u, bool pt) {
    constexpr ImU32 kGreen = IM_COL32(107, 219, 120, 255);
    constexpr ImU32 kAlert = IM_COL32(235, 68, 56, 255);
    if (u.memory_all > 0 && u.memory >= u.memory_all * 0.92f) {
        return {pt ? "GARGALO: VRAM LOTADA" : "BOTTLENECK: VRAM FULL",
                pt ? "Reduza Resolucao, MSAA ou Ray Tracing" : "Lower Resolution, MSAA, or Ray Tracing", kAlert};
    }
    if (u.graphics >= 92.0f) {
        return {pt ? "GARGALO: PLACA DE VIDEO (GPU)" : "BOTTLENECK: GPU BOUND",
                pt ? "Ative Upscaling ou reduza efeitos GPU no F10" : "Enable Upscaling or lower GPU effects in F10",
                kAmber};
    }
    if (u.processor >= 88.0f) {
        return {pt ? "GARGALO: PROCESSADOR (CPU)" : "BOTTLENECK: CPU BOUND",
                pt ? "Reduza Distancia de Visao ou Populacao no F10" : "Lower Draw Distance or Population in F10",
                kAmber};
    }
    if (g_frames.Mean() > 0 && g_frames.Slow() > g_frames.Mean() * 1.8f && g_frames.Slow() > 25.0f) {
        return {pt ? "STUTTERING (PICOS DE FRAME)" : "STUTTERING (FRAME SPIKES)",
                pt ? "1% low alto; shaders ou limite de CPU/disco" : "High 1% low; shaders or CPU/disk spikes", kAmber};
    }
    return {pt ? "DESEMPENHO EQUILIBRADO" : "BALANCED PERFORMANCE",
            pt ? "F10 abre configuracoes ao vivo" : "Press F10 for live settings", kGreen};
}

std::vector<CostItem> TopConsumers(bool pt) {
    std::vector<CostItem> items;
    auto push = [&](const char* en, const char* pt_name, const char* domain, float w) {
        items.push_back({pt ? pt_name : en, domain, w});
    };
    if (ray_tracing::g_available) {
        if (ray_tracing::g_shadows) push("RT Shadows", "Sombras Ray Tracing", "GPU", 1.00f);
        if (ray_tracing::g_occlusion) push("RT Ambient Occlusion", "Oclusao Ray Tracing", "GPU", 0.95f);
        if (ray_tracing::g_road_reflections) push("RT Road Reflections", "Reflexos RT na Pista", "GPU", 0.95f);
        if (ray_tracing::g_car_reflections) push("RT Car Reflections", "Reflexos RT nos Carros", "GPU", 0.90f);
        if (ray_tracing::g_bounce) push("RT Bounced Light", "Luz Indireta RT", "GPU", 0.90f);
    }
    if (app::Get().msaa >= 4)
        push("MSAA 4x", "MSAA 4x", "GPU", 0.80f);
    else if (app::Get().msaa >= 2)
        push("MSAA 2x", "MSAA 2x", "GPU", 0.50f);
    if (app::Get().render_percent > 100)
        push("Supersampling (>100%)", "Resolucao >100%", "GPU",
             std::min(0.95f, float(app::Get().render_percent - 100) / 100.0f + 0.45f));
    if (effects::g_city_lights) push("City Lights", "Luzes da Cidade", "GPU", 0.72f);
    if (effects::g_ambient_occlusion) push("Ambient Occlusion", "Oclusao Ambiental", "GPU", 0.65f);
    if (effects::g_sharp_reflections) push("Sharp Wet Reflections", "Reflexos Nitidos", "GPU", 0.65f);
    if (effects::g_headlight_shadows) push("Headlight Shadows", "Sombras dos Farois", "GPU", 0.62f);
    if (effects::g_lamp_shadows) push("Street Lamp Shadows", "Sombras de Postes", "GPU", 0.60f);
    if (effects::g_bounced_light) push("Bounced Light", "Luz Rebatida", "GPU", 0.52f);
    if (effects::g_light_beams) push("Volumetric Light Beams", "Feixes de Luz", "GPU", 0.44f);
    if (effects::g_clouds) push("Volumetric Clouds", "Nuvens Volumetricas", "GPU", 0.42f);
    if (effects::g_motion_blur) push("Motion Blur", "Desfoque de Movimento", "GPU", 0.38f);
    if (effects::g_surface_relief) push("Surface Relief", "Relevo de Superficie", "GPU", 0.36f);
    if (effects::g_car_shine) push("Car Paint & Shine", "Brilho da Pintura", "GPU", 0.34f);
    if (effects::g_low_mist) push("Avenue Low Mist", "Nevoa Baixa", "GPU", 0.28f);
    if (draw_distance::g_percent > 100)
        push("Draw Distance", "Distancia de Visao", "CPU",
             std::min(0.85f, float(draw_distance::g_percent - 100) / 250.0f + 0.30f));
    if (draw_distance::g_car_percent > 150)
        push("Car Draw Distance", "Distancia de Carros", "CPU",
             std::min(0.75f, float(draw_distance::g_car_percent - 100) / 350.0f + 0.25f));
    if (draw_distance::g_people_many > 100)
        push("Pedestrian Density", "Densidade de Pedestres", "CPU",
             std::min(0.70f, float(draw_distance::g_people_many - 100) / 150.0f + 0.25f));

    std::ranges::stable_sort(items, [](const CostItem& a, const CostItem& b) { return a.weight > b.weight; });
    if (items.size() > 8) items.resize(8);
    return items;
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
    const bool pt = language::Translated();
    const float size = 14.5f * unit, sub_sz = 12.5f * unit;
    const usage::Reading u = usage::Get();
    const Bottleneck b = Diagnose(u, pt);
    const auto consumers = TopConsumers(pt);

    const float pad = 15 * unit, row_h = 22 * unit, graph_h = 40 * unit;
    const float width = 370 * unit;
    at.y += Head(list, at, width, unit);

    const float header_h = 54 * unit;
    const float metrics_h = 24 * unit;
    const float list_h = consumers.empty() ? row_h : float(consumers.size()) * row_h + 24 * unit;
    const float total_h = graph_h + 14 * unit + header_h + metrics_h + list_h + 14 * unit;
    ImVec2 to{at.x + width, at.y + total_h};
    list->AddRectFilled(at, to, kPanel);
    list->AddLine(at, {to.x, at.y}, kLine, 1);

    Graph(list, {at.x + pad, at.y + 8 * unit}, {to.x - pad, at.y + 8 * unit + graph_h}, unit);
    float y = at.y + graph_h + 16 * unit;

    list->AddRectFilled({at.x + pad, y}, {to.x - pad, y + header_h - 6 * unit}, IM_COL32(255, 255, 255, 14), 5 * unit);
    list->AddRectFilled({at.x + pad, y}, {at.x + pad + 4 * unit, y + header_h - 6 * unit}, b.color, 2 * unit);
    list->AddText(g_strong, size, {at.x + pad + 12 * unit, y + 6 * unit}, b.color, b.title.c_str());
    list->AddText(g_words, sub_sz, {at.x + pad + 12 * unit, y + 26 * unit}, kDim, b.hint.c_str());
    y += header_h;

    std::string tele = Format("%.1f ms  |  1%%: %s FPS", g_frames.Mean(), Rate(g_frames.Slow()).c_str());
    if (u.graphics >= 0) tele += Format("  |  GPU %.0f%%", u.graphics);
    if (u.processor >= 0) tele += Format("  |  CPU %.0f%%", u.processor);
    list->AddText(g_words, sub_sz, {at.x + pad, y + 2 * unit}, kText, tele.c_str());
    y += metrics_h;

    list->AddLine({at.x + pad, y}, {to.x - pad, y}, kLine, 1);
    y += 8 * unit;
    const char* sec = pt ? "MAIORES CONSUMIDORES ATIVOS" : "HEAVIEST ACTIVE SETTINGS";
    list->AddText(g_strong, sub_sz, {at.x + pad, y}, kAmber, sec);
    y += 18 * unit;

    if (consumers.empty()) {
        list->AddText(g_words, size, {at.x + pad, y}, kDim,
                      pt ? "Nenhum efeito pesado ativo" : "No heavy effects active");
        return;
    }

    const float bar_w = 82 * unit, bar_h = 7 * unit;
    for (const auto& item : consumers) {
        list->AddText(g_words, size, {at.x + pad, y}, kText, item.name.c_str());
        const float tag_x = to.x - pad - bar_w - 36 * unit;
        list->AddText(g_strong, sub_sz, {tag_x, y + 2 * unit},
                      item.domain[0] == 'C' ? IM_COL32(130, 195, 255, 220) : kDim, item.domain);
        const float bx = to.x - pad - bar_w;
        const float by = y + (size - bar_h) * 0.5f + 1 * unit;
        list->AddRectFilled({bx, by}, {bx + bar_w, by + bar_h}, IM_COL32(255, 255, 255, 24), 3 * unit);
        const ImU32 fill_col = item.weight >= 0.75f ? IM_COL32(235, 68, 56, 255) : kAmber;
        list->AddRectFilled({bx, by}, {bx + bar_w * std::clamp(item.weight, 0.1f, 1.0f), by + bar_h}, fill_col,
                            3 * unit);
        y += row_h;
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
