#include "launcher/option_page.h"

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "app/app.h"
#include "launcher/dlss_panel.h"
#include "launcher/game_check.h"
#include "launcher/hardware.h"
#include "launcher/hud_preview.h"
#include "menu/ui.h"
#include "launcher/words.h"
#include "menu/option_help.h"
#include "menu/option_view.h"

using namespace ui;
using option_list::Page;

namespace launcher::option_page {

namespace {

constexpr float kListWidth = 640;

constexpr Page kSubs[] = {Page::Video,   Page::Graphics, Page::Light, Page::Colour, Page::Surfaces,
                          Page::Effects, Page::Weather,  Page::Lens,  Page::Rays};
int g_sub = 0;

// its row goes by the renderer, and there is none yet
void WithoutRenderer(option_list::Option& o) {
    if (std::string_view(o.label) != "HDR OUTPUT") return;
    o.value = app::Get().hdr_output ? "ON" : "OFF";
    o.step = [](int) {
        app::Get().hdr_output ^= true;
        app::Save();
    };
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

}  // namespace

void Draw(Group group, ImVec2 from, ImVec2 size) {
    Page page = group == Group::Display ? Page::Display : Page::General;
    if (group == Group::Graphics) {
        std::vector<std::string> names;
        for (Page sub : kSubs) names.push_back(option_help::PageName(sub));
        g_sub = Pills(from, names, g_sub);
        page = kSubs[g_sub];
        from.y += S(kPillsHeight);
        size.y -= S(kPillsHeight);
    }
    if (group == Group::System) {
        constexpr Page kSystem[] = {Page::General, Page::Sound};
        static int at = 0;
        at = Pills(from, {option_help::PageName(kSystem[0]), option_help::PageName(kSystem[1])}, at);
        page = kSystem[at];
        from.y += S(kPillsHeight);
        size.y -= S(kPillsHeight);
    }
    ImVec2 side{from.x + S(kListWidth + 20), from.y}, side_size{size.x - S(kListWidth + 20), size.y};
    if (page == Page::Rays && !option_view::Any(page)) {
        ImDrawList* list = ImGui::GetWindowDrawList();
        Panel(list, from, {size.x, S(90)});
        WriteLine(list, kBody, {from.x + S(24), from.y + S(45)}, Paint(kDim),
                  words::Get(hardware::Get().rays ? words::NeedsOtherApi : words::NeedsRtx), size.x - S(48));
        return;
    }
    option_list::g_no_renderer = true;
    const bool changed = option_view::Rows(page, from, {S(kListWidth), size.y}, WithoutRenderer);
    option_list::g_no_renderer = false;
    if (changed) hardware::Offer();
    constexpr float kDlssHeight = 160, kComputerHeight = 186;
    float below = 0;
    if (page == Page::Graphics && hardware::Get().dlss) {
        below = S(kDlssHeight + 14);
        dlss_panel::Card({side.x, side.y + size.y - S(kDlssHeight)}, {side_size.x, S(kDlssHeight)});
    } else if (page == Page::General) {
        below = S(kComputerHeight + 14);
        Computer({side.x, side.y + size.y - S(kComputerHeight)}, {side_size.x, S(kComputerHeight)});
    }
    static constexpr option_view::Picture kPreview{hud_preview::Has, hud_preview::Draw};
    option_view::About(side, {side_size.x, size.y - below}, &kPreview);
}

}  // namespace launcher::option_page
