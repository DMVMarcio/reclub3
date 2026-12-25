#include "launcher/home_page.h"

#include <string>

#include "launcher/dlss_panel.h"
#include "launcher/hardware.h"
#include "launcher/profiles.h"
#include "launcher/ui.h"
#include "launcher/words.h"

using namespace launcher::ui;
using namespace launcher::profiles;

namespace launcher::home_page {

namespace {

struct CardText {
    words::Word name, text;
};
constexpr CardText kCards[kReady] = {{words::Original, words::OriginalText},
                                     {words::Light, words::LightText},
                                     {words::Balanced, words::BalancedText},
                                     {words::Complete, words::CompleteText},
                                     {words::Ultra, words::UltraText}};

void Card(Profile p, ImVec2 from, ImVec2 size, bool chosen, bool recommended) {
    bool runs = !hardware::Known() || Runs(p);
    ImGui::PushID(p);
    ImGui::BeginDisabled(!runs || !hardware::Known());
    Area a = Touch("##card", from, size);
    ImGui::EndDisabled();
    ImGui::PopID();
    float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f, 12), on = Ease(a.id + 1, chosen ? 1.0f : 0.0f, 10);
    float fade = Ease(a.id + 3, runs ? 1.0f : 0.38f);
    ImDrawList* list = ImGui::GetWindowDrawList();
    from.y -= S(6) * lit;
    ImVec2 to = from + size;
    float round = S(10);
    list->AddRectFilled(from, to, Paint(Mix(kPanel, kPanelHover, lit)), round);
    if (on > 0.01f) {
        // lit from below, as by the lamps under a car; short of the corners, which it does not round
        ImU32 clear = Paint(kAmber, 0), glow = Paint(kAmber, 0.24f * on);
        list->AddRectFilledMultiColor({from.x + S(1), to.y - S(110)}, {to.x - S(1), to.y - round}, clear, clear, glow,
                                      glow);
        list->AddRectFilled({from.x + S(1), to.y - round}, {to.x - S(1), to.y - S(1)}, glow, round,
                            ImDrawFlags_RoundCornersBottom);
    }
    list->AddRect(from, to, Paint(Mix({1, 1, 1, 0.09f + 0.14f * lit}, kAmber, on)), round, 0, S(1 + on));
    ImVec2 middle{(from.x + to.x) / 2, from.y + S(66)};
    Dial(list, a.id, middle, S(42), Weight(p), lit * fade);
    WriteMiddle(list, kHeading, {middle.x, from.y + S(136)}, Paint(Mix(kText, kAmber, on), fade),
                words::Get(kCards[p].name));
    std::string text = words::Get(runs ? kCards[p].text : words::NeedsRtx);
    // line by line, each in the middle
    float wrap = size.x - S(28), y = from.y + S(156);
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.size(), space = end;
        while (Measure(kSmall, text.substr(start, end - start)).x > wrap) {
            space = text.rfind(' ', end - 1);
            if (space == text.npos || space <= start) break;
            end = space;
        }
        WriteMiddle(list, kSmall, {middle.x, y + S(8)}, Paint(kDim, fade), text.substr(start, end - start));
        y += S(18);
        start = end < text.size() ? end + 1 : end;
    }
    if (recommended) {
        std::string badge = words::Get(words::Recommended);
        ImVec2 half{Measure(kSmall, badge).x / 2 + S(9), S(11)}, at{middle.x, from.y};
        list->AddRectFilled({at.x - half.x, at.y - half.y}, {at.x + half.x, at.y + half.y}, Paint(kAmber), half.y);
        WriteMiddle(list, kSmall, at, Paint({0.08f, 0.05f, 0, 1}), badge);
    }
    Focus(list, {from, to, a.id, a.over, a.held, a.focused, a.clicked}, round);
    if (a.clicked) Choose(p);
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Write(list, kTab, {from.x + S(4), from.y + S(10)}, Paint(kAmber), "DUB EDITION REMIX");
    Write(list, kHero, {from.x, from.y + S(18)}, Paint(kText), "MIDNIGHT CLUB 3");
    Write(list, kBody, {from.x + S(4), from.y + S(130)}, Paint(kDim), words::Get(words::Tagline));
    if (dlss_panel::Offered() && !dlss_panel::Busy() &&
        Button("##dlss", {from.x + S(4), from.y + S(168)}, S(190, 38), words::Get(words::DlssGet), Look::Plain))
        dlss_panel::Ask();

    constexpr float kGap = 14, kHeight = 222;
    Profile now = Now();
    float top = from.y + size.y - S(kHeight), head = top - S(34);
    WriteLine(list, kStrong, {from.x + S(4), head}, Paint(kText), words::Get(words::ChooseProfile));
    if (now == kCustom) {
        std::string custom = words::Get(words::Custom);
        float x = from.x + S(16) + Measure(kStrong, words::Get(words::ChooseProfile)).x;
        ImVec2 box{Measure(kSmall, custom).x + S(20), S(24)};
        list->AddRectFilled({x, head - box.y / 2}, {x + box.x, head + box.y / 2}, Paint(kAmber, 0.18f), box.y / 2);
        WriteLine(list, kSmall, {x + S(10), head}, Paint(kAmber), custom);
    } else if (HasCustom()) {
        std::string back = words::Get(words::BackToCustom);
        ImVec2 box{Measure(kStrong, back).x + S(36), S(32)};
        if (Button("##back", {from.x + size.x - box.x, head - box.y / 2}, box, back, Look::Plain)) Choose(kCustom);
    }
    float wide = (size.x - S(kGap) * float(kReady - 1)) / float(kReady);
    for (int i = 0; i < kReady; i++)
        Card(Profile(i), {from.x + (wide + S(kGap)) * float(i), top}, {wide, S(kHeight)}, now == i,
             hardware::Known() && Recommended() == i);
}

}  // namespace launcher::home_page
