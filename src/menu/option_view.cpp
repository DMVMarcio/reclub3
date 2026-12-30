#include "menu/option_view.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "common/utf8.h"
#include "menu/menu_text.h"
#include "menu/option_help.h"

using namespace ui;
using option_list::Option;
using option_list::Page;

namespace option_view {

namespace {

std::string g_about;  // the row the pointer or the keyboard was last on

std::string Translate(const std::string& text) { return utf8::From(menu_text::Translate(text)); }

// the values slide in from the side they were stepped to
struct Step {
    ImGuiID row = 0;
    int way = 0;
    double when = -1;
} g_step;
bool g_slid = false;  // a knob was held in this frame

// Read anew a few times a second, as some rows ask Windows for the monitors
const std::vector<Option>& Options(Page page, Fit fit, bool changed = false) {
    static std::vector<Option> list;
    static Page shown{};
    static double next = 0;
    double now = ImGui::GetTime();
    if (changed || page != shown || now >= next || list.empty()) {
        list = option_list::List(page);
        if (fit) std::ranges::for_each(list, fit);
        shown = page;
        next = now + 0.3;
    }
    return list;
}

// where the arrows of the keyboard and the controller, and a click, step the row; 0 for nowhere
int Way(const Area& a, bool on_off, float middle) {
    if (a.clicked) return !on_off && a.over && ImGui::GetIO().MousePos.x < middle ? -1 : 1;
    if (!a.focused) return 0;
    int way = int(ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight) ||
                  ImGui::IsKeyPressed(ImGuiKey_GamepadLStickRight)) -
              int(ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft) ||
                  ImGui::IsKeyPressed(ImGuiKey_GamepadLStickLeft));
    if (way) ImGui::NavMoveRequestCancel();
    return way;
}

void CostLine(ImDrawList* list, ImVec2 at, int cost) {
    constexpr ImVec4 kColors[option_help::kCosts] = {kGreen, kGreen, kAmber, kRed};
    Write(list, kSmall, at, Paint(kFaint), option_help::CostTitle());
    for (int i = 0; i < 3; i++) {
        float full = Ease(ImGui::GetID("##cost") + ImGuiID(i), i < cost ? 1.0f : 0.0f, 12), x = at.x + S(46) * float(i);
        ImVec2 box{x, at.y + S(26)};
        list->AddRectFilled(box, box + S(40, 6), Paint({1, 1, 1, 0.12f}), S(3));
        if (full > 0.05f) list->AddRectFilled(box, {box.x + S(40) * full, box.y + S(6)}, Paint(kColors[cost]), S(3));
    }
    WriteLine(list, kStrong, {at.x + S(152), at.y + S(29)}, Paint(kColors[cost]), option_help::CostName(cost));
}

// The line of an option that slides. A press on it takes the knob there, and it follows until let go
void Slide(ImDrawList* list, const Area& a, const Option& o, ImVec2 from, float width, float lit) {
    static ImGuiID held = 0;
    static int at = 0;
    const float x = ImGui::GetIO().MousePos.x, reach = S(12);
    const bool on = x >= from.x - reach && x <= from.x + width + reach;
    if (a.held && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && on) held = a.id;
    int shown = o.slide.at;
    if (held == a.id) {
        const float part = std::clamp((x - from.x) / width, 0.0f, 1.0f) * 100;
        const int to = int(std::lround(part / float(o.slide.step))) * o.slide.step;
        if (!a.held) held = 0;
        if (to != at || !a.held) o.slide.set(to, !a.held);
        shown = at = to;
        g_slid = true;
    }
    Slider(list, from, width, Ease(a.id + 2, float(shown) / 100, 24), lit);
    const std::string value = std::to_string(shown) + "%";
    WriteLine(list, kStrong, {from.x + width + S(66) - Measure(kStrong, value).x, from.y}, Paint(kText), value);
}

}  // namespace

bool Any(Page page, Fit fit) { return !Options(page, fit).empty(); }

int Row(const Option& o, ImVec2 from, float width) {
    constexpr float kValue = 250;  // the room of the value with its arrows
    ImDrawList* list = ImGui::GetWindowDrawList();
    Area a = Touch(o.label, from, {width, S(kRowHeight)});
    float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f, 16), y = (a.from.y + a.to.y) / 2, right = a.to.x - S(18);
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    if (lit > 0.01f)
        list->AddRectFilled({a.from.x, y - S(11) * lit}, {a.from.x + S(3), y + S(11) * lit}, Paint(kAmber), S(2));
    WriteLine(list, kStrong, {a.from.x + S(20), y}, Paint(Mix(kDim, kText, 0.4f + 0.6f * lit)), Translate(o.label),
              width - S(kValue + 50));
    float middle = right - S(kValue / 2);
    if (o.action) {
        Arrow(list, {right - S(4), y}, S(9), Paint(Mix(kFaint, kAmber, lit)));
    } else if (o.slide.at >= 0) {
        Slide(list, a, o, {right - S(kValue), y}, S(kValue - 66), lit);
    } else if (o.OnOff()) {
        Toggle(list, a.id, {right, y}, o.value == "ON", lit);
    } else {
        ImU32 arrow = Paint(Mix(kFaint, kAmber, lit));
        Arrow(list, {right - S(kValue) + S(8), y}, -S(9), arrow);
        Arrow(list, {right - S(4), y}, S(9), arrow);
        std::string value = Translate(o.value.substr(0, o.value.find(" (PRIMARY)")));
        float room = S(kValue - 44), wide = std::min(Measure(kStrong, value).x, room);
        float t = g_step.row == a.id ? std::clamp(float(ImGui::GetTime() - g_step.when) / 0.16f, 0.0f, 1.0f) : 1;
        float slide = float(g_step.way) * S(16) * (1 - t) * (1 - t);
        WriteLine(list, kStrong, {middle - wide / 2 + slide, y}, Paint(kText, t), value, room);
    }
    Focus(list, a, S(8));
    if (a.Lit()) g_about = o.label;
    int way = o.action ? int(a.clicked) : Way(a, o.OnOff(), middle);
    if (o.slide.at >= 0 && a.clicked && a.over) way = 0;  // the knob went there already
    if (way) g_step = {a.id, way, ImGui::GetTime()};
    return way;
}

bool Rows(Page page, ImVec2 from, ImVec2 size, Fit fit) {
    ImGui::SetCursorScreenPos(from);
    ImGui::PushID(int(page));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        "##rows", size, ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const std::vector<Option>& options = Options(page, fit);
    // one of this page, once it opens: later it may be a row beside these
    static Page about_of = Page::Tools;
    if (std::exchange(about_of, page) != page && !options.empty() &&
        std::ranges::none_of(options, [](const Option& o) { return o.label == g_about; }))
        g_about = options.front().label;
    float whole = float(options.size()) * S(kRowHeight + kRowGap) - S(kRowGap) + S(4);
    float most = std::max(whole - size.y, 0.0f);
    Scroll(most);
    float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);
    int step = 0;
    size_t stepped = 0;
    for (size_t i = 0; i < options.size(); i++)
        if (int way = Row(options[i], {from.x + S(2), top + S(kRowHeight + kRowGap) * float(i)}, size.x - S(14))) {
            step = way;
            stepped = i;
        }
    ImGui::SetCursorScreenPos({from.x, top + whole - S(4)});
    ImGui::Dummy({1, 1});
    ScrollBar(from, size, whole);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopID();
    if (std::exchange(g_slid, false)) {
        Options(page, fit, true);
        return true;
    }
    if (!step) return false;
    Option chosen = options[stepped];  // a step makes the list anew
    chosen.step(step);
    Options(page, fit, true);
    return true;
}

void About(ImVec2 from, ImVec2 size, const Picture* picture) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    if (g_about.empty()) return;
    // the words come up anew with each row
    static std::string shown;
    static double since = 0;
    if (shown != g_about) {
        shown = g_about;
        since = ImGui::GetTime();
    }
    float t = std::clamp(float(ImGui::GetTime() - since) / 0.2f, 0.0f, 1.0f);
    option_help::Help help = option_help::About(g_about);
    float x = from.x + S(24) + S(10) * (1 - t) * (1 - t), wrap = size.x - S(48), y = from.y;
    float words = S(56) + Measure(kBody, help.text, wrap).y, cost = help.cost >= 0 ? S(62) : S(14);
    if (picture && picture->has(g_about)) {
        float high = std::min(size.x * 9 / 16, size.y - words - cost);
        picture->draw(list, g_about, {from.x + 1, from.y + 1}, {size.x - 2, high});
        y += high - S(10);
    }
    WriteLine(list, kHeading, {x, y + S(36)}, Paint(kText, t), Translate(g_about), wrap);
    Write(list, kBody, {x, y + S(60)}, Paint(kDim, t), help.text, wrap);
    if (help.cost >= 0) CostLine(list, {x, y + S(16) + words}, help.cost);
}

}  // namespace option_view
