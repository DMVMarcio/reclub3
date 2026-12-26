#include "launcher/home_page.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "app/app.h"
#include "common/upscaling.h"
#include "launcher/dlss_panel.h"
#include "launcher/hardware.h"
#include "launcher/own_profiles.h"
#include "launcher/profile_editor.h"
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
constexpr float kGap = 14, kHeight = 222, kRoom = 18;  // room: above and below the cards, for what stands out of them
constexpr int kInView = 5;

// what an own profile is about, in a few words
std::string Summary(const own_profiles::Values& values) {
    auto of = [&](const char* key) {
        auto found = values.find(key);
        return found == values.end() ? 0u : found->second;
    };
    std::vector<std::string> parts;
    if (of("ray_shadows") || of("ray_occlusion") || of("ray_road_reflections") || of("ray_car_reflections") ||
        of("ray_bounced_light"))
        parts.push_back(words::Get(words::RayTracing));
    constexpr const char* kUpscaling[] = {"", "FSR 1", "FSR 3", "DLSS"};
    if (uint32_t method = of("upscaling"); method && method < std::size(kUpscaling))
        parts.push_back(kUpscaling[method]);
    if (uint32_t msaa = of("msaa")) parts.push_back("MSAA " + std::to_string(msaa) + "x");
    uint32_t cap = of("console_frame_rate") ? 30 : of("fps_cap");
    if (cap > app::kFpsCapRefresh) parts.push_back(std::to_string(cap) + " fps");
    std::string text;
    for (const std::string& part : parts) text += (text.empty() ? "" : " \xC2\xB7 ") + part;
    return text;
}

struct Shown {
    std::string name, text;
    ImVec4 color;
    bool own, runs, chosen, recommended;
};

Shown Describe(int id, int now) {
    Shown s{.color = kAmber, .own = id >= kReady, .runs = Runs(id), .chosen = now == id, .recommended = false};
    if (s.own) {
        const own_profiles::Own& own = own_profiles::All()[size_t(id - kReady)];
        s.name = profile_editor::NameOf(own);
        s.text = Summary(s.chosen ? own_profiles::Current() : own.values);
        s.color = profile_editor::Color(own.color);
    } else {
        s.runs = s.runs || !hardware::Known();
        s.name = words::Get(kCards[id].name);
        s.text = words::Get(s.runs ? kCards[id].text : words::NeedsRtx);
        s.recommended = hardware::Known() && Recommended() == id;
    }
    return s;
}

void PencilButton(int id, ImVec2 middle, float lit) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    float r = S(14);
    Area a = Touch("##edit", {middle.x - r, middle.y - r}, {r * 2, r * 2});
    float on = Ease(a.id, a.Lit() ? 1.0f : 0.0f);
    list->AddCircleFilled(middle, r, Paint({1, 1, 1, 0.08f + 0.16f * on}), 24);
    ImU32 ink = Paint(Mix(kDim, kText, std::max(on, lit)));
    float s = S(5);
    list->AddLine({middle.x - s, middle.y + s}, {middle.x + s * 0.7f, middle.y - s * 0.7f}, ink, S(2.6f));
    list->AddTriangleFilled({middle.x - s * 1.5f, middle.y + s * 1.5f}, {middle.x - s * 1.35f, middle.y + s * 0.6f},
                            {middle.x - s * 0.6f, middle.y + s * 1.35f}, ink);
    Focus(list, a, r);
    if (a.clicked) profile_editor::Edit(id);
}

void Card(int id, ImVec2 from, ImVec2 size, int now) {
    Shown s = Describe(id, now);
    ImGui::PushID(id);
    ImGui::BeginDisabled(!s.runs || !hardware::Known());
    if (s.own) ImGui::SetNextItemAllowOverlap();
    Area a = Touch("##card", from, size);
    if (ImGui::IsItemFocused() && a.focused) ImGui::SetScrollHereX(0.5f);
    ImGui::EndDisabled();
    float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f, 12), on = Ease(a.id + 1, s.chosen ? 1.0f : 0.0f, 10);
    float fade = Ease(a.id + 3, s.runs ? 1.0f : 0.38f);
    ImDrawList* list = ImGui::GetWindowDrawList();
    from.y -= S(6) * lit;
    ImVec2 to = from + size;
    float round = S(8);
    list->AddRectFilled(from, to, Paint(Mix(kPanel, kPanelHover, lit)), round);
    if (on > 0.01f) {
        // the squares of the game's title bars come up from below
        list->PushClipRect({from.x + S(1), from.y}, {to.x - S(1), to.y - S(4)}, true);
        ui::Mosaic(list, {from.x, to.y - S(92)}, {size.x, S(92)}, s.own ? s.color : kRed, 0.5f * on, true);
        list->PopClipRect();
    }
    // a band of its colour along the foot, as wide as the card once it is chosen
    float band = size.x * (s.own ? 1 : on);
    if (band > 1)
        list->AddRectFilled({(from.x + to.x - band) / 2, to.y - S(4)}, {(from.x + to.x + band) / 2, to.y},
                            Paint(s.color, s.own ? 0.35f + 0.65f * on : on), round, ImDrawFlags_RoundCornersBottom);
    list->AddRect(from, to, Paint(Mix({1, 1, 1, 0.10f + 0.16f * lit}, s.color, on)), round, 0, S(1 + on));
    ImVec2 middle{(from.x + to.x) / 2, from.y + S(66)};
    Dial(list, a.id, middle, S(42), Weight(id), lit * fade);
    float room = size.x - S(28), wide = std::min(Measure(kHeading, s.name).x, room);
    WriteLine(list, kHeading, {middle.x - wide / 2, from.y + S(136)}, Paint(Mix(kText, s.color, on), fade), s.name,
              room);
    WriteWrapped(list, kSmall, {middle.x, from.y + S(156)}, Paint(kDim, fade), s.text, room);
    if (s.recommended) {
        std::string badge = words::Get(words::Recommended);
        ImVec2 half{Measure(kSmall, badge).x / 2 + S(9), S(11)}, at{middle.x, from.y};
        list->AddRectFilled({at.x - half.x, at.y - half.y}, {at.x + half.x, at.y + half.y}, Paint(kAmber), S(3));
        WriteMiddle(list, kSmall, at, Paint({0.08f, 0.05f, 0, 1}), badge);
    }
    Focus(list, {from, to, a.id, a.over, a.held, a.focused, a.clicked}, round);
    if (s.own) PencilButton(id, {to.x - S(24), from.y + S(24)}, lit);
    ImGui::PopID();
    if (a.clicked) Choose(id);
}

// The player's own first, then the ready ones: more than fit go on to the side
void Cards(ImVec2 from, ImVec2 size, int now) {
    std::vector<int> ids;
    for (int i = 0; i < Count(); i++) ids.push_back(kReady + i);
    for (int i = 0; i < kReady; i++) ids.push_back(i);
    float wide = (size.x - S(kGap) * float(kInView - 1)) / float(kInView);
    float whole = (wide + S(kGap)) * float(ids.size()) - S(kGap), most = std::max(whole - size.x, 0.0f);
    static float target = -1;
    static int shown = -2, count = -1;
    ImGui::SetCursorScreenPos({from.x, from.y - S(kRoom)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##cards", {size.x, S(kHeight + kRoom * 2)}, ImGuiChildFlags_NavFlattened,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                          ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_HorizontalScrollbar);
    float at = ImGui::GetScrollX(), step = wide + S(kGap);
    if (shown != now || count != Count()) {  // the chosen one comes into view
        shown = now;
        count = Count();
        auto place = std::ranges::find(ids, now);
        if (place != ids.end()) {
            float left = step * float(place - ids.begin());
            if (left < at || left + wide > at + size.x) target = std::clamp(left - (size.x - wide) / 2, 0.0f, most);
        }
    }
    const ImGuiIO& io = ImGui::GetIO();
    float wheel = io.MouseWheel + io.MouseWheelH;
    if (wheel && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        target = std::clamp((target < 0 ? at : target) - wheel * step, 0.0f, most);
    float left = ImGui::GetWindowPos().x - at;
    for (size_t i = 0; i < ids.size(); i++)
        Card(ids[i], {std::round(left + step * float(i)), from.y}, {wide, S(kHeight)}, now);
    ImGui::SetCursorScreenPos({left + whole - 1, from.y});
    ImGui::Dummy({1, 1});
    if (target >= 0) {
        float go = (target - at) * std::min(io.DeltaTime * 12, 1.0f);
        bool there = std::abs(target - at) <= 1;
        ImGui::SetScrollX(there ? target : at + (std::abs(go) < 1 ? std::copysign(1.0f, target - at) : go));
        if (there) target = -1;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (most <= 0) return;
    ImDrawList* list = ImGui::GetWindowDrawList();
    for (int side : {-1, 1}) {
        bool more = side < 0 ? at > 1 : at < most - 1;
        float on = Ease(side < 0 ? "##more-left" : "##more-right", more ? 1.0f : 0.0f);
        if (on < 0.02f) continue;
        ImVec2 middle{side < 0 ? from.x - S(6) : from.x + size.x + S(6), from.y + S(kHeight / 2)};
        float r = S(17);
        ImGui::BeginDisabled(!more);
        Area a = Touch(side < 0 ? "##left" : "##right", {middle.x - r, middle.y - r}, {r * 2, r * 2});
        ImGui::EndDisabled();
        list->AddCircleFilled(middle, r, Paint({0.02f, 0.02f, 0.025f, 0.94f}, on), 32);
        list->AddCircle(middle, r, Paint(a.Lit() ? kAmber : kFaint, on), 32, S(1.5f));
        Arrow(list, middle, S(9) * float(side), Paint(a.Lit() ? kAmber : kText, on));
        if (a.clicked) target = std::clamp((target < 0 ? at : target) + step * float(side) * 2, 0.0f, most);
    }
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Write(list, kTab, {from.x + S(4), from.y + S(10)}, Paint(kAmber), "DUB EDITION REMIX");
    Write(list, kHero, {from.x + S(3), from.y + S(21)}, Paint(kRed, 0.9f), "MIDNIGHT CLUB 3");
    Write(list, kHero, {from.x, from.y + S(18)}, Paint(kText), "MIDNIGHT CLUB 3");
    Write(list, kBody, {from.x + S(4), from.y + S(130)}, Paint(kDim), words::Get(words::Tagline));
    if (dlss_panel::Offered() && !dlss_panel::Busy() &&
        Button("##dlss", {from.x + S(4), from.y + S(168)}, S(190, 38), words::Get(words::DlssGet), Look::Plain))
        dlss_panel::Ask();

    int now = Now();
    float top = from.y + size.y - S(kHeight), head = top - S(38);
    std::string title = words::Get(words::ChooseProfile);
    WriteLine(list, kStrong, {from.x + S(4), head}, Paint(kText), title);
    if (now == kNone) {
        std::string custom = words::Get(words::Custom);
        float x = from.x + S(16) + Measure(kStrong, title).x;
        ImVec2 box{Measure(kSmall, custom).x + S(20), S(24)};
        list->AddRectFilled({x, head - box.y / 2}, {x + box.x, head + box.y / 2}, Paint(kAmber, 0.18f), S(4));
        WriteLine(list, kSmall, {x + S(10), head}, Paint(kAmber), custom);
    }
    std::string make = words::Get(now == kNone ? words::SaveAsProfile : words::NewProfile);
    ImVec2 box{Measure(kStrong, make).x + S(54), S(34)}, at{from.x + size.x - box.x, head - box.y / 2};
    if (Button("##new", at, box, "     " + make, now == kNone ? Look::Main : Look::Plain)) profile_editor::New();
    ImU32 ink = Paint(now == kNone ? kText : kAmber);
    ImVec2 plus{at.x + S(20), head};
    list->AddLine({plus.x - S(6), plus.y}, {plus.x + S(6), plus.y}, ink, S(2));
    list->AddLine({plus.x, plus.y - S(6)}, {plus.x, plus.y + S(6)}, ink, S(2));
    Cards({from.x, top}, size, now);
}

}  // namespace launcher::home_page
