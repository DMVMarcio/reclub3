#include "launcher/option_page.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <vector>

#include "app/app.h"
#include "launcher/dlss_panel.h"
#include "launcher/game_check.h"
#include "launcher/hardware.h"
#include "launcher/hud_preview.h"
#include "launcher/ui.h"
#include "launcher/words.h"
#include "menu/option_list.h"

using namespace launcher::ui;
using option_list::Option;
using option_list::Page;

namespace launcher::option_page {

namespace {

constexpr float kRow = 48, kGap = 6, kListWidth = 640, kSubHeight = 46;

struct Sub {
    words::Word name;
    Page page;
};
constexpr Sub kSubs[] = {{words::SubScreen, Page::Video},
                         {words::SubQuality, Page::Graphics},
                         {words::SubLight, Page::Light},
                         {words::SubEffects, Page::Effects},
                         {words::SubRays, Page::Rays}};
int g_sub = 0;
std::string g_about;  // the row the pointer or the keyboard was last on

// the values slide in from the side they were stepped to
struct Step {
    ImGuiID row = 0;
    int way = 0;
    double when = -1;
} g_step;

// Read anew a few times a second, as some rows ask Windows for the monitors
const std::vector<Option>& Options(Page page, bool changed = false) {
    static std::vector<Option> list;
    static Page shown{};
    static double next = 0;
    double now = ImGui::GetTime();
    if (changed || page != shown || now >= next || list.empty()) {
        list = option_list::List(page);
        if (page == Page::General) {
            std::vector<Option> camera = option_list::List(Page::Camera);  // a page of its own in the game's menu
            std::ranges::move(camera, std::back_inserter(list));
        }
        for (Option& o : list) {
            if (std::string_view(o.label) != "HDR OUTPUT") continue;
            // its row goes by the renderer, and there is none yet
            o.value = app::Get().hdr_output ? "ON" : "OFF";
            o.step = [](int) {
                app::Get().hdr_output ^= true;
                app::Save();
            };
        }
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

// the step asked for, if any
int Row(const Option& o, ImVec2 from, float width) {
    constexpr float kValue = 250;  // the room of the value with its arrows
    ImDrawList* list = ImGui::GetWindowDrawList();
    Area a = Touch(o.label, from, {width, S(kRow)});
    float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f, 16), y = (a.from.y + a.to.y) / 2, right = a.to.x - S(18);
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    if (lit > 0.01f)
        list->AddRectFilled({a.from.x, y - S(11) * lit}, {a.from.x + S(3), y + S(11) * lit}, Paint(kAmber), S(2));
    WriteLine(list, kStrong, {a.from.x + S(20), y}, Paint(Mix(kDim, kText, 0.4f + 0.6f * lit)),
              words::Translate(o.label), width - S(kValue + 50));
    float middle = right - S(kValue / 2);
    if (o.OnOff()) {
        Toggle(list, a.id, {right, y}, o.value == "ON", lit);
    } else {
        ImU32 arrow = Paint(Mix(kFaint, kAmber, lit));
        Arrow(list, {right - S(kValue) + S(8), y}, -S(9), arrow);
        Arrow(list, {right - S(4), y}, S(9), arrow);
        std::string value = words::Translate(o.value.substr(0, o.value.find(" (PRIMARY)")));
        float room = S(kValue - 44), wide = std::min(Measure(kStrong, value).x, room);
        float t = g_step.row == a.id ? std::clamp(float(ImGui::GetTime() - g_step.when) / 0.16f, 0.0f, 1.0f) : 1;
        float slide = float(g_step.way) * S(16) * (1 - t) * (1 - t);
        WriteLine(list, kStrong, {middle - wide / 2 + slide, y}, Paint(kText, t), value, room);
    }
    Focus(list, a, S(8));
    if (a.Lit()) g_about = o.label;
    int way = Way(a, o.OnOff(), middle);
    if (way) g_step = {a.id, way, ImGui::GetTime()};
    return way;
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

void Rows(Page page, ImVec2 from, ImVec2 size) {
    ImGui::SetCursorScreenPos(from);
    ImGui::PushID(int(page));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        "##rows", size, ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const std::vector<Option>& options = Options(page);
    if (std::ranges::none_of(options, [](const Option& o) { return o.label == g_about; }) && !options.empty())
        g_about = options.front().label;
    float whole = float(options.size()) * S(kRow + kGap) - S(kGap) + S(4);
    float most = std::max(whole - size.y, 0.0f);
    Scroll(most);
    float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);
    int step = 0;
    size_t stepped = 0;
    for (size_t i = 0; i < options.size(); i++)
        if (int way = Row(options[i], {from.x + S(2), top + S(kRow + kGap) * float(i)}, size.x - S(14))) {
            step = way;
            stepped = i;
        }
    ImGui::SetCursorScreenPos({from.x, top + whole - S(4)});
    ImGui::Dummy({1, 1});
    if (most > 0) {
        float bar = size.y * size.y / whole, at = ImGui::GetScrollY() / most * (size.y - bar),
              x = from.x + size.x - S(4);
        ImGui::GetWindowDrawList()->AddRectFilled({x, from.y + at}, {x + S(3), from.y + at + bar}, Paint(kText, 0.22f),
                                                  S(2));
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopID();
    if (!step) return;
    Option chosen = options[stepped];  // a step makes the list anew
    chosen.step(step);
    hardware::Offer();
    Options(page, true);
}

void Panel(ImDrawList* list, ImVec2 from, ImVec2 size) {
    list->AddRectFilled(from, from + size, Paint(kPanel), S(10));
    list->AddRect(from, from + size, Paint(kLine), S(10));
}

void CostLine(ImDrawList* list, ImVec2 at, int cost) {
    constexpr words::Word kNames[] = {words::CostNone, words::CostLow, words::CostMedium, words::CostHigh};
    constexpr ImVec4 kColors[] = {kGreen, kGreen, kAmber, kRed};
    Write(list, kSmall, at, Paint(kFaint), words::Get(words::Cost));
    for (int i = 0; i < 3; i++) {
        float full = Ease(ImGui::GetID("##cost") + ImGuiID(i), i < cost ? 1.0f : 0.0f, 12), x = at.x + S(46) * float(i);
        ImVec2 box{x, at.y + S(26)};
        list->AddRectFilled(box, box + S(40, 6), Paint({1, 1, 1, 0.12f}), S(3));
        if (full > 0.05f) list->AddRectFilled(box, {box.x + S(40) * full, box.y + S(6)}, Paint(kColors[cost]), S(3));
    }
    WriteLine(list, kStrong, {at.x + S(152), at.y + S(29)}, Paint(kColors[cost]), words::Get(kNames[cost]));
}

void About(ImVec2 from, ImVec2 size) {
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
    words::Help help = words::About(g_about);
    float x = from.x + S(24) + S(10) * (1 - t) * (1 - t), wrap = size.x - S(48), y = from.y;
    float words = S(56) + Measure(kBody, help.text, wrap).y, cost = help.cost >= 0 ? S(62) : S(14);
    if (hud_preview::Has(g_about)) {
        float high = std::min(size.x * 9 / 16, size.y - words - cost);
        hud_preview::Draw(list, g_about, {from.x + 1, from.y + 1}, {size.x - 2, high});
        y += high - S(10);
    }
    WriteLine(list, kHeading, {x, y + S(36)}, Paint(kText, t), words::Translate(g_about), wrap);
    Write(list, kBody, {x, y + S(60)}, Paint(kDim, t), help.text, wrap);
    if (help.cost >= 0) CostLine(list, {x, y + S(16) + words}, help.cost);
}

void Computer(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    const hardware::Card& card = hardware::Get();
    float x = from.x + S(24), right = from.x + size.x - S(24), y = from.y + S(28);
    WriteLine(list, kTab, {x, y}, Paint(kText), words::Get(words::ThisPc));
    auto line = [&](words::Word name, const std::string& value, ImVec4 color) {
        y += S(28);
        std::string label = words::Get(name);
        WriteLine(list, kSmall, {x, y}, Paint(kFaint), label);
        float room = right - x - Measure(kSmall, label).x - S(16);
        WriteLine(list, kSmall, {right - std::min(Measure(kSmall, value).x, room), y}, Paint(color), value, room);
    };
    auto state = [](bool on) { return words::Get(on ? words::Available : words::Unavailable); };
    line(words::GraphicsCard, card.name.empty() ? "..." : card.name, kText);
    line(words::Memory, std::to_string(int(std::lround(card.memory))) + " GB", kText);
    line(words::RayTracing, state(card.rays), card.rays ? kGreen : kDim);
    if (Button("##folder", {x, from.y + size.y - S(56)}, {size.x - S(48), S(38)}, words::Get(words::OpenFolder),
               Look::Plain))
        game_check::OpenFolder();
}

void SubTabs(ImVec2 from) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    float x = from.x + S(2), y = from.y + S(15);
    float left = 0, right = 0;
    for (int i = 0; i < int(std::size(kSubs)); i++) {
        std::string name = words::Get(kSubs[i].name);
        float wide = Measure(kStrong, name).x + S(28);
        ImGui::PushID(i);
        Area a = Touch("##sub", {x, from.y}, {wide, S(30)});
        ImGui::PopID();
        float lit = Ease(a.id, i == g_sub ? 1.0f : a.Lit() ? 0.6f : 0.0f);
        if (i == g_sub) left = a.from.x, right = a.to.x;
        if (a.clicked) g_sub = i;
        // the pill below is drawn first, from where it slid to on the last frame
        list->ChannelsSetCurrent(1);
        WriteLine(list, kStrong, {x + S(14), y}, Paint(Mix(kDim, kText, lit)), name);
        Focus(list, a, S(15));
        list->ChannelsSetCurrent(0);
        x += wide + S(6);
    }
    if (right <= left) return;
    float scale = S(1);
    float l = Ease("##pill-left", left / scale, 16) * scale, r = Ease("##pill-right", right / scale, 16) * scale;
    list->AddRectFilled({l, from.y}, {r, from.y + S(30)}, Paint({1, 1, 1, 0.10f}), S(15));
    list->AddRect({l, from.y}, {r, from.y + S(30)}, Paint(kAmber, 0.6f), S(15));
}

}  // namespace

void Draw(Group group, ImVec2 from, ImVec2 size) {
    Page page = group == Group::Display ? Page::Display : Page::General;
    if (group == Group::Graphics) {
        ImDrawList* list = ImGui::GetWindowDrawList();
        list->ChannelsSplit(2);
        SubTabs(from);
        list->ChannelsMerge();
        page = kSubs[g_sub].page;
        from.y += S(kSubHeight);
        size.y -= S(kSubHeight);
    }
    ImVec2 side{from.x + S(kListWidth + 20), from.y}, side_size{size.x - S(kListWidth + 20), size.y};
    if (page == Page::Rays && Options(page).empty()) {
        ImDrawList* list = ImGui::GetWindowDrawList();
        Panel(list, from, {size.x, S(90)});
        WriteLine(list, kBody, {from.x + S(24), from.y + S(45)}, Paint(kDim),
                  words::Get(hardware::Get().rays ? words::NeedsD3D12 : words::NeedsRtx), size.x - S(48));
        return;
    }
    Rows(page, from, {S(kListWidth), size.y});
    constexpr float kDlssHeight = 160, kComputerHeight = 186;
    float below = 0;
    if (page == Page::Graphics && hardware::Get().dlss) {
        below = S(kDlssHeight + 14);
        dlss_panel::Card({side.x, side.y + size.y - S(kDlssHeight)}, {side_size.x, S(kDlssHeight)});
    } else if (page == Page::General) {
        below = S(kComputerHeight + 14);
        Computer({side.x, side.y + size.y - S(kComputerHeight)}, {side_size.x, S(kComputerHeight)});
    }
    About(side, {side_size.x, size.y - below});
}

}  // namespace launcher::option_page
