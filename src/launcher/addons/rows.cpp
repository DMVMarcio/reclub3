#include "launcher/addons/rows.h"

#include <algorithm>

#include "menu/ui.h"

using namespace ui;

namespace launcher::rows {

namespace {

constexpr float kRow = 66, kGap = 6;

// one that moves its row up or down
bool Mover(ImDrawList* list, const char* id, ImVec2 from, bool up, bool can) {
    ImGui::BeginDisabled(!can);
    Area a = Touch(id, from, S(30, 30));
    ImGui::EndDisabled();
    float lit = Ease(a.id, can && a.Lit() ? 1.0f : 0.0f), way = up ? -1.0f : 1.0f;
    ImVec2 m{from.x + S(15), from.y + S(15)};
    list->AddRectFilled(a.from, a.to, Paint({1, 1, 1, 0.10f * lit}), S(6));
    ImVec2 points[] = {{m.x - S(6), m.y - S(3) * way}, {m.x, m.y + S(3) * way}, {m.x + S(6), m.y - S(3) * way}};
    list->AddPolyline(points, 3, Paint(Mix(kDim, kAmber, lit), can ? 1 : 0.25f), 0, S(2));
    Focus(list, a, S(6));
    return a.clicked && can;
}

Act One(const Row& row, size_t at, size_t count, ImVec2 from, float width, std::string& chosen, bool& sure) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::PushID(row.key.c_str());
    ImGui::SetNextItemAllowOverlap();
    Area a = Touch("##row", from, {width, S(kRow)});
    const bool shown = row.key == chosen;
    float lit = Ease(a.id, a.Lit() ? 1.0f : shown ? 0.55f : 0.0f, 16), on = Ease(a.id + 3, row.on ? 1.0f : 0.45f);
    float y = (a.from.y + a.to.y) / 2, right = a.to.x - S(18);
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    if (shown) list->AddRectFilled({a.from.x, y - S(16)}, {a.from.x + S(3), y + S(16)}, Paint(kAmber), S(2));
    WriteMiddle(list, kTab, {a.from.x + S(28), y}, Paint(row.on ? kAmber : kFaint), std::to_string(at + 1));
    const float room = width - S(220);
    WriteLine(list, kStrong, {a.from.x + S(54), y - S(11)}, Paint(kText, on), row.name, room);
    WriteLine(list, kSmall, {a.from.x + S(54), y + S(12)}, Paint(row.there ? kDim : kRed, on), row.facts, room);
    Focus(list, a, S(8));
    if (a.clicked || a.focused) {
        if (chosen != row.key) sure = false;
        chosen = row.key;
    }
    Act act = Act::None;
    if (Mover(list, "##up", {right - S(128), y - S(15)}, true, at > 0)) act = Act::Up;
    if (Mover(list, "##down", {right - S(96), y - S(15)}, false, at + 1 < count)) act = Act::Down;
    Area t = Touch("##on", {right - S(50), y - S(18)}, S(56, 36));
    Toggle(list, t.id, {right, y}, row.on, Ease(t.id, t.Lit() ? 1.0f : 0.0f));
    Focus(list, t, S(16));
    if (t.clicked) act = Act::Switch;
    ImGui::PopID();
    return act;
}

}  // namespace

Did Draw(const char* id, ImVec2 from, ImVec2 size, const std::vector<Row>& all, std::string& chosen, bool& sure) {
    ImGui::SetCursorScreenPos(from);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        id, size, ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float whole = float(all.size()) * S(kRow + kGap) + S(4);
    Scroll(std::max(whole - size.y, 0.0f));
    const float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);
    Did did;
    for (size_t i = 0; i < all.size(); i++)
        if (Act act = One(all[i], i, all.size(), {from.x + S(2), top + S(kRow + kGap) * float(i)}, size.x - S(14),
                          chosen, sure);
            act != Act::None)
            did = {act, i};
    ImGui::SetCursorScreenPos({from.x, top + whole - S(4)});
    ImGui::Dummy({1, 1});
    ScrollBar(from, size, whole);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    return did;
}

void Empty(ImVec2 from, ImVec2 size, const std::string& title, const std::string& text) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    size.x -= S(12);
    list->AddRectFilled(from, from + size, Paint(kPanel), S(10));
    list->AddRect(from, from + size, Paint(kLine), S(10));
    const float middle = from.x + size.x / 2, y = from.y + size.y / 2;
    WriteWrapped(list, kHeading, {middle, y - S(52)}, Paint(kText), title, size.x - S(80));
    WriteWrapped(list, kBody, {middle, y - S(6)}, Paint(kDim), text, size.x - S(120));
}

}  // namespace launcher::rows
