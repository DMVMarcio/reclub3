#include "menu/ui.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <span>
#include <utility>

#include "menu/fonts.h"

namespace ui {

namespace {

bool g_focus_next = false;
float g_scale = 1;

ImFont* g_fonts[kFaces] = {};
constexpr struct {
    std::span<const unsigned char> (*data)();
    float size;
} kFonts[kFaces] = {{fonts::Medium, 14.5f},
                    {fonts::Medium, 17},
                    {fonts::SemiBold, 17},
                    {fonts::CondensedBoldItalic, 22},
                    {fonts::CondensedBoldItalic, 32},
                    {fonts::CondensedBoldItalic, 104}};

// a font keeps the size it was loaded in, and the game's window may change its own
float Pixels(Face face) { return std::round(S(kFonts[face].size)); }

constexpr float kPi = 3.14159265f;

ImVec2 Around(ImVec2 middle, float radius, float angle) {
    return {middle.x + std::cos(angle) * radius, middle.y + std::sin(angle) * radius};
}

}  // namespace

void SetScale(float pixels) { g_scale = pixels; }

void LoadFonts(int faces) {
    static const ImWchar kLetters[] = {0x20, 0xFF, 0x2013, 0x2026, 0};
    static const ImWchar kPlain[] = {0x20, 0x7E, 0};
    for (int i = 0; i < faces; i++) {
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        const std::span<const unsigned char> data = kFonts[i].data();
        g_fonts[i] =
            ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data.data()), int(data.size()),
                                                       Pixels(Face(i)), &config, i == kHero ? kPlain : kLetters);
    }
}

float S(float units) { return units * g_scale; }
ImVec2 S(float x, float y) { return {S(x), S(y)}; }
ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }

ImU32 Paint(ImVec4 color, float alpha) {
    color.w *= std::clamp(alpha, 0.0f, 1.0f);
    return ImGui::GetColorU32(color);
}

ImVec4 Mix(ImVec4 a, ImVec4 b, float t) {
    auto mix = [t](float x, float y) { return x + (y - x) * t; };
    return {mix(a.x, b.x), mix(a.y, b.y), mix(a.z, b.z), mix(a.w, b.w)};
}

float Ease(ImGuiID id, float target, float speed) {
    static ImGuiStorage values;
    float* value = values.GetFloatRef(id, target);
    *value += (target - *value) * (1 - std::exp(-speed * std::min(ImGui::GetIO().DeltaTime, 0.05f)));
    if (std::abs(target - *value) < 0.0005f) *value = target;
    return *value;
}

float Ease(const char* id, float target, float speed) { return Ease(ImGui::GetID(id), target, speed); }

std::string Bytes(uint64_t bytes) {
    char text[32];
    const double mega = double(bytes) / (1 << 20);
    std::snprintf(text, sizeof(text), mega < 1000 ? "%.0f MB" : "%.1f GB", mega < 1000 ? std::ceil(mega) : mega / 1024);
    return text;
}

ImVec2 Measure(Face face, const std::string& text, float wrap) {
    return g_fonts[face]->CalcTextSizeA(Pixels(face), 1e9f, wrap, text.c_str());
}

void Write(ImDrawList* list, Face face, ImVec2 at, ImU32 color, const std::string& text, float wrap) {
    list->AddText(g_fonts[face], Pixels(face), at, color, text.c_str(), nullptr, wrap);
}

void WriteSized(ImDrawList* list, ImVec2 middle, float pixels, ImU32 color, const std::string& text) {
    ImFont* font = g_fonts[kHeading];
    ImVec2 size = font->CalcTextSizeA(pixels, 1e9f, 0, text.c_str());
    list->AddText(font, pixels, {middle.x - size.x / 2, middle.y - size.y / 2}, color, text.c_str());
}

void WriteMiddle(ImDrawList* list, Face face, ImVec2 middle, ImU32 color, const std::string& text) {
    ImVec2 size = Measure(face, text);
    Write(list, face, {middle.x - size.x / 2, middle.y - size.y / 2}, color, text);
}

void WriteLine(ImDrawList* list, Face face, ImVec2 at, ImU32 color, const std::string& text, float room) {
    ImVec2 size = Measure(face, text);
    float fit = std::min(1.0f, room / std::max(size.x, 1.0f));
    list->AddText(g_fonts[face], Pixels(face) * fit, {at.x, at.y - size.y * fit / 2}, color, text.c_str());
}

void WriteWrapped(ImDrawList* list, Face face, ImVec2 top, ImU32 color, const std::string& text, float room) {
    float line = Pixels(face) * 1.24f, y = top.y + line / 2;
    for (size_t start = 0; start < text.size();) {
        size_t end = text.size();
        while (Measure(face, text.substr(start, end - start)).x > room) {
            size_t space = text.rfind(' ', end - 1);
            if (space == text.npos || space <= start) break;
            end = space;
        }
        WriteMiddle(list, face, {top.x, y}, color, text.substr(start, end - start));
        y += line;
        start = end < text.size() ? end + 1 : end;
    }
}

void Mosaic(ImDrawList* list, ImVec2 from, ImVec2 size, ImVec4 color, float alpha, bool up) {
    float square = S(11.5f);
    int across = int(size.x / square) + 1, down = int(size.y / square) + 1;
    for (int x = 0; x < across; x++)
        for (int y = 0; y < down; y++) {
            float dice = float((x * 7919 + y * 104729 + x * y * 131) % 97) / 97;
            float part = up ? float(y + 1) / float(down) : float(x) / float(across);
            if (dice > part * 0.75f) continue;
            ImVec2 at{from.x + float(x) * square, from.y + float(y) * square};
            ImVec2 to{std::min(at.x + square - S(1), from.x + size.x), std::min(at.y + square - S(1), from.y + size.y)};
            if (to.x > at.x && to.y > at.y)
                list->AddRectFilled(at, to, Paint(color, alpha * (0.35f + 0.65f * dice) * part));
        }
}

void Heading(ImDrawList* list, ImVec2 from, float width, const std::string& text) {
    float height = S(kHeadingHeight), round = S(8);
    list->AddRectFilled(from, {from.x + width, from.y + height}, Paint({0.36f, 0.025f, 0.03f, 1}), round,
                        ImDrawFlags_RoundCornersTop);
    list->AddRectFilled(from, {from.x + S(14), from.y + height}, Paint({0.50f, 0.51f, 0.50f, 1}), round,
                        ImDrawFlags_RoundCornersTopLeft);
    Mosaic(list, {from.x + width * 0.36f, from.y}, {width * 0.64f - round, height}, kRed, 0.62f);
    list->AddLine({from.x, from.y + height}, {from.x + width, from.y + height}, Paint({0.75f, 0.75f, 0.73f, 0.8f}),
                  S(1.5f));
    WriteLine(list, kHeading, {from.x + S(28), from.y + height / 2}, Paint(kText), text, width - S(48));
}

void FocusNext() { g_focus_next = true; }

Area Touch(const char* id, ImVec2 from, ImVec2 size) {
    ImGui::SetCursorScreenPos(from);
    Area a{from, from + size};
    a.clicked = ImGui::InvisibleButton(id, size);
    a.id = ImGui::GetItemID();
    if (std::exchange(g_focus_next, false)) {
        ImGui::SetFocusID(a.id, ImGui::GetCurrentWindow());
        ImGui::GetCurrentContext()->NavDisableHighlight = false;
    }
    a.over = ImGui::IsItemHovered();
    a.held = ImGui::IsItemActive();
    a.focused = ImGui::IsItemFocused() && ImGui::GetIO().NavVisible;
    if (a.over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return a;
}

void Focus(ImDrawList* list, const Area& area, float round) {
    if (area.focused)
        list->AddRect({area.from.x - S(2), area.from.y - S(2)}, {area.to.x + S(2), area.to.y + S(2)}, Paint(kAmber),
                      round + S(2), 0, S(2));
}

bool Button(const char* id, ImVec2 from, ImVec2 size, const std::string& text, Look look, bool enabled) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::BeginDisabled(!enabled);
    Area a = Touch(id, from, size);
    ImGui::EndDisabled();
    float lit = Ease(a.id, enabled && a.Lit() ? 1.0f : 0.0f), fade = enabled ? 1 : 0.4f;
    float push = a.held ? S(1) : 0;
    ImVec2 to{a.to.x, a.to.y + push};
    from.y += push;
    float round = S(6);
    if (look == Look::Main)
        list->AddRectFilled(from, to, Paint(Mix(kRed, {0.98f, 0.24f, 0.18f, 1}, lit), fade), round);
    else if (look == Look::Plain)
        list->AddRectFilled(from, to, Paint({1, 1, 1, 0.07f + 0.09f * lit}, fade), round);
    if (look == Look::Plain) list->AddRect(from, to, Paint({1, 1, 1, 0.14f + 0.2f * lit}, fade), round);
    ImVec4 color = Mix(look == Look::Quiet ? kDim : kText, kText, lit);
    ImVec2 middle{(from.x + to.x) / 2, (from.y + to.y) / 2};
    float room = size.x - S(16);
    WriteLine(list, kStrong, {middle.x - std::min(Measure(kStrong, text).x, room) / 2, middle.y}, Paint(color, fade),
              text, room);
    Focus(list, a, round);
    return a.clicked && enabled;
}

bool TextField(const char* id, ImVec2 from, ImVec2 size, char* text, size_t room, ImGuiInputTextFlags flags) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(from, from + size, Paint({1, 1, 1, 0.07f}), S(6));
    ImGui::PushFont(g_fonts[kBody]);
    ImGui::SetCursorScreenPos({from.x + S(14), from.y + (size.y - ImGui::GetFontSize()) / 2});
    ImGui::PushItemWidth(size.x - S(28));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    ImGui::PushStyleColor(ImGuiCol_NavHighlight, ImVec4(0, 0, 0, 0));
    ImVec4 marked = kAmber;
    marked.w = 0.35f;
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, marked);
    const bool done = ImGui::InputText(
        id, text, room, flags | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    const bool on = ImGui::IsItemActive() || ImGui::IsItemFocused();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    ImGui::PopItemWidth();
    ImGui::PopFont();
    list->AddRect(from, from + size, Paint(on ? kAmber : kLine), S(6), 0, S(on ? 1.6f : 1));
    return done;
}

void Toggle(ImDrawList* list, ImGuiID id, ImVec2 right_middle, bool on, float lit) {
    float t = Ease(id + 1, on ? 1.0f : 0.0f, 16);
    float w = S(44), h = S(24), r = h / 2;
    ImVec2 from{right_middle.x - w, right_middle.y - r}, to{right_middle.x, right_middle.y + r};
    list->AddRectFilled(from, to, Paint(Mix({1, 1, 1, 0.13f + 0.08f * lit}, kAmber, t)), r);
    ImVec2 knob{from.x + r + (w - h) * t, right_middle.y};
    list->AddCircleFilled(knob, r - S(3.5f), Paint(Mix({0.86f, 0.86f, 0.86f, 1}, {0.10f, 0.07f, 0.02f, 1}, t)), 24);
}

void Progress(ImDrawList* list, ImVec2 from, ImVec2 size, float part) {
    float r = size.y / 2, done = std::clamp(part, 0.0f, 1.0f) * size.x;
    list->AddRectFilled(from, from + size, Paint({1, 1, 1, 0.12f}), r);
    if (done < size.y) return;
    ImVec2 to{from.x + done, from.y + size.y};
    list->AddRectFilled(from, to, Paint(kAmber), r);
    // a glint that runs along it, so that a slow line does not look like a stopped one
    float run = float(std::fmod(ImGui::GetTime() * 0.7, 1.4)) * done, width = S(60);
    list->PushClipRect(from, to, true);
    ImU32 clear = Paint({1, 1, 1, 0}), white = Paint({1, 1, 1, 0.55f});
    list->AddRectFilledMultiColor({from.x + run - width, from.y}, {from.x + run, to.y}, clear, white, white, clear);
    list->PopClipRect();
}

void Slider(ImDrawList* list, ImVec2 from, float width, float part, float lit) {
    const float r = S(3), x = from.x + width * std::clamp(part, 0.0f, 1.0f);
    list->AddRectFilled({from.x, from.y - r}, {from.x + width, from.y + r}, Paint({1, 1, 1, 0.13f + 0.08f * lit}), r);
    if (x > from.x) list->AddRectFilled({from.x, from.y - r}, {x, from.y + r}, Paint(kAmber), r);
    list->AddCircleFilled({x, from.y}, S(8 + 1.5f * lit), Paint({0.95f, 0.95f, 0.94f, 1}), 24);
}

void Check(ImDrawList* list, ImVec2 middle, float size, ImU32 color) {
    ImVec2 points[] = {{middle.x - size * 0.5f, middle.y + size * 0.02f},
                       {middle.x - size * 0.12f, middle.y + size * 0.4f},
                       {middle.x + size * 0.55f, middle.y - size * 0.38f}};
    list->AddPolyline(points, 3, color, 0, std::max(size * 0.2f, 1.5f));
}

void Arrow(ImDrawList* list, ImVec2 middle, float size, ImU32 color) {
    ImVec2 points[] = {{middle.x - size * 0.3f, middle.y - std::abs(size) * 0.6f},
                       {middle.x + size * 0.3f, middle.y},
                       {middle.x - size * 0.3f, middle.y + std::abs(size) * 0.6f}};
    list->AddPolyline(points, 3, color, 0, S(2));
}

void Panel(ImDrawList* list, ImVec2 from, ImVec2 size) {
    list->AddRectFilled(from, from + size, Paint(kPanel), S(10));
    list->AddRect(from, from + size, Paint(kLine), S(10));
}

int Pills(ImVec2 from, const std::vector<std::string>& names, int at) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->ChannelsSplit(2);
    float x = from.x + S(2), y = from.y + S(15);
    float left = 0, right = 0;
    int chosen = at;
    for (int i = 0; i < int(names.size()); i++) {
        float wide = Measure(kStrong, names[size_t(i)]).x + S(28);
        ImGui::PushID(i);
        Area a = Touch("##sub", {x, from.y}, {wide, S(30)});
        ImGui::PopID();
        float lit = Ease(a.id, i == at ? 1.0f : a.Lit() ? 0.6f : 0.0f);
        if (i == at) left = a.from.x, right = a.to.x;
        if (a.clicked) chosen = i;
        // the pill below is drawn first, from where it slid to on the last frame
        list->ChannelsSetCurrent(1);
        WriteLine(list, kStrong, {x + S(14), y}, Paint(Mix(kDim, kText, lit)), names[size_t(i)]);
        Focus(list, a, S(15));
        x += wide + S(6);
    }
    list->ChannelsSetCurrent(0);
    if (right > left) {
        float scale = S(1);
        float l = Ease("##pill-left", left / scale, 16) * scale, r = Ease("##pill-right", right / scale, 16) * scale;
        list->AddRectFilled({l, from.y}, {r, from.y + S(30)}, Paint({1, 1, 1, 0.10f}), S(15));
        list->AddRect({l, from.y}, {r, from.y + S(30)}, Paint(kAmber, 0.6f), S(15));
    }
    list->ChannelsMerge();
    return chosen;
}

void Scroll(float most) {
    static float target = -1;
    static ImGuiID page = 0;
    float at = ImGui::GetScrollY(), wheel = ImGui::GetIO().MouseWheel;
    if (page != ImGui::GetID("##scroll")) {
        page = ImGui::GetID("##scroll");
        target = -1;
    }
    if (wheel && ImGui::IsWindowHovered()) target = std::clamp((target < 0 ? at : target) - wheel * S(110), 0.0f, most);
    if (target < 0) return;
    float left = target - at, go = left * std::min(ImGui::GetIO().DeltaTime * 14, 1.0f);
    if (std::abs(left) <= 1) {
        ImGui::SetScrollY(target);
        target = -1;
    } else {
        ImGui::SetScrollY(at + (std::abs(go) < 1 ? std::copysign(1.0f, left) : go));
    }
}

void ScrollBar(ImVec2 from, ImVec2 size, float whole) {
    float most = whole - size.y;
    if (most <= 0) return;
    float bar = size.y * size.y / whole, at = ImGui::GetScrollY() / most * (size.y - bar), x = from.x + size.x - S(4);
    ImGui::GetWindowDrawList()->AddRectFilled({x, from.y + at}, {x + S(3), from.y + at + bar}, Paint(kText, 0.22f),
                                              S(2));
}

void Dial(ImDrawList* list, ImGuiID id, ImVec2 middle, float radius, float level, float lit) {
    constexpr float kFrom = kPi * 0.83f, kTurn = kPi * 1.34f, kRedLine = 0.8f;
    constexpr int kMarks = 10;
    auto angle = [&](float t) { return kFrom + kTurn * t; };
    list->PathArcTo(middle, radius, angle(0), angle(1), 40);
    list->PathStroke(Paint({1, 1, 1, 0.16f}), 0, S(3));
    list->PathArcTo(middle, radius, angle(kRedLine), angle(1), 12);
    list->PathStroke(Paint(kRed, 0.9f), 0, S(3));
    // the needle trembles as over an engine that is being revved
    float shake = lit * 0.02f * std::sin(float(ImGui::GetTime()) * 31) * std::sin(float(ImGui::GetTime()) * 17);
    float t = Ease(id + 2, std::min(level + 0.07f * lit, 1.0f), 7) + shake;
    list->PathArcTo(middle, radius, angle(0), angle(std::min(t, kRedLine)), 40);
    list->PathStroke(Paint(kAmber), 0, S(3));
    for (int i = 0; i <= kMarks; i++) {
        float a = angle(float(i) / kMarks);
        bool red = float(i) / kMarks >= kRedLine;
        list->AddLine(Around(middle, radius * 0.86f, a), Around(middle, radius * (i % 2 ? 0.80f : 0.73f), a),
                      Paint(red ? kRed : kText, 0.75f), S(1.5f));
    }
    list->AddLine(Around(middle, -radius * 0.14f, angle(t)), Around(middle, radius * 0.70f, angle(t)), Paint(kRed),
                  S(2.5f));
    list->AddCircleFilled(middle, S(5), Paint({0.75f, 0.75f, 0.75f, 1}), 16);
}

}  // namespace ui
