#include "launcher/addons/packs_section.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/paths.h"
#include "common/texture_packs.h"
#include "launcher/addons/cover.h"
#include "launcher/files.h"
#include "launcher/addons/folder_question.h"
#include "launcher/addons/folders_section.h"
#include "launcher/addons/foot.h"
#include "launcher/addons/pack_count.h"
#include "launcher/addons/pack_install.h"
#include "launcher/ui.h"
#include "launcher/words.h"

using namespace launcher::ui;
using texture_packs::Pack;

namespace launcher::packs_section {

namespace {

constexpr float kRow = 66, kGap = 6, kListWidth = 640;

struct State {
    bool looked = false;
    int folders = 0;     // folders_section::Changes() at the last look
    std::string chosen;  // the folder of the pack the panel tells about
    bool sure = false;   // asked once about removing it
};
State g;

void LookAgain() {
    texture_packs::Look();
    texture_packs::Changed();
    pack_count::Look();
}

// what is known about it in a line: who made it, its version, what it holds
std::string Facts(const Pack& pack) {
    if (!pack.there) return words::Get(words::PackAway);
    std::string out;
    auto add = [&](const std::string& part) {
        if (!part.empty()) out += (out.empty() ? "" : "  \xC2\xB7  ") + part;
    };
    add(pack.author);
    add(pack.version);
    if (pack_count::Count count; pack_count::Get(pack.folder, count)) {
        add(words::With(words::PackPictures, std::to_string(count.pictures)));
        add(Bytes(count.bytes));
    }
    return out;
}

// one that moves its pack up or down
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

enum class Act { None, Up, Down, Switch };

Act Row(const Pack& pack, size_t at, size_t count, ImVec2 from, float width) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::PushID(pack.folder.c_str());
    ImGui::SetNextItemAllowOverlap();
    Area a = Touch("##pack", from, {width, S(kRow)});
    const bool shown = pack.folder == g.chosen;
    float lit = Ease(a.id, a.Lit() ? 1.0f : shown ? 0.55f : 0.0f, 16), on = Ease(a.id + 3, pack.on ? 1.0f : 0.45f);
    float y = (a.from.y + a.to.y) / 2, right = a.to.x - S(18);
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    if (shown) list->AddRectFilled({a.from.x, y - S(16)}, {a.from.x + S(3), y + S(16)}, Paint(kAmber), S(2));
    WriteMiddle(list, kTab, {a.from.x + S(28), y}, Paint(pack.on ? kAmber : kFaint), std::to_string(at + 1));
    const float room = width - S(220);
    WriteLine(list, kStrong, {a.from.x + S(54), y - S(11)}, Paint(kText, on), pack.name, room);
    WriteLine(list, kSmall, {a.from.x + S(54), y + S(12)}, Paint(pack.there ? kDim : kRed, on), Facts(pack), room);
    Focus(list, a, S(8));
    if (a.clicked || a.focused) {
        if (g.chosen != pack.folder) g.sure = false;
        g.chosen = pack.folder;
    }
    Act act = Act::None;
    if (Mover(list, "##up", {right - S(128), y - S(15)}, true, at > 0)) act = Act::Up;
    if (Mover(list, "##down", {right - S(96), y - S(15)}, false, at + 1 < count)) act = Act::Down;
    Area t = Touch("##on", {right - S(50), y - S(18)}, S(56, 36));
    Toggle(list, t.id, {right, y}, pack.on, Ease(t.id, t.Lit() ? 1.0f : 0.0f));
    Focus(list, t, S(16));
    if (t.clicked) act = Act::Switch;
    ImGui::PopID();
    return act;
}

void Rows(ImVec2 from, ImVec2 size) {
    std::vector<Pack>& packs = texture_packs::All();
    ImGui::SetCursorScreenPos(from);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        "##packs", size, ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float whole = float(packs.size()) * S(kRow + kGap) + S(4);
    Scroll(std::max(whole - size.y, 0.0f));
    const float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);
    Act act = Act::None;
    size_t on = 0;
    for (size_t i = 0; i < packs.size(); i++)
        if (Act a = Row(packs[i], i, packs.size(), {from.x + S(2), top + S(kRow + kGap) * float(i)}, size.x - S(14));
            a != Act::None) {
            act = a;
            on = i;
        }
    ImGui::SetCursorScreenPos({from.x, top + whole - S(4)});
    ImGui::Dummy({1, 1});
    ScrollBar(from, size, whole);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (act == Act::None) return;
    if (act == Act::Switch) packs[on].on = !packs[on].on;
    if (act == Act::Up) std::swap(packs[on], packs[on - 1]);
    if (act == Act::Down) std::swap(packs[on], packs[on + 1]);
    texture_packs::Changed();
    pack_count::Sort();
}

void Empty(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    size.x -= S(12);
    list->AddRectFilled(from, from + size, Paint(kPanel), S(10));
    list->AddRect(from, from + size, Paint(kLine), S(10));
    const float middle = from.x + size.x / 2, y = from.y + size.y / 2;
    WriteWrapped(list, kHeading, {middle, y - S(52)}, Paint(kText), words::Get(words::PacksNone), size.x - S(80));
    WriteWrapped(list, kBody, {middle, y - S(6)}, Paint(kDim), words::Get(words::PacksNoneText), size.x - S(120));
}

// the ways to install one, or how far the one under way has come
void Foot(ImVec2 from, float width) {
    const pack_install::State now = pack_install::Now();
    width -= S(12);
    if (pack_install::Busy()) {
        if (foot::Installing(from, width, now.name, now.done, now.whole)) pack_install::Cancel();
        return;
    }
    if (now.phase == pack_install::Phase::Failed) {
        constexpr words::Word kFaults[] = {words::PackFault, words::PackFault, words::PackFaultNone,
                                           words::PackFaultRoom, words::PackFaultWrite};
        if (foot::Fault(from, width, words::Get(kFaults[size_t(now.fault)]))) pack_install::Dismiss();
        return;
    }
    const float each = (width - S(20)) / 3;
    if (Button("##zip", from, {each, S(42)}, words::Get(words::PackFromZip), Look::Main))
        for (const std::filesystem::path& path : files::Choose(files::Kind::Zip))
            pack_install::Add(path, pack_install::Way::Copy);
    if (Button("##folder", {from.x + each + S(10), from.y}, {each, S(42)}, words::Get(words::PackFromFolder),
               Look::Plain))
        for (const std::filesystem::path& path : files::Choose(files::Kind::Folder))
            folder_question::Ask(folder_question::Kind::Textures, path);
    if (Button("##open", {from.x + (each + S(10)) * 2, from.y}, {each, S(42)}, words::Get(words::PacksFolder),
               Look::Quiet))
        files::Show(texture_packs::Into());
}

// the switch for all of them, the same as the option in the graphics
float Master(ImVec2 from, float width) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Area a = Touch("##all", from, {width, S(48)});
    float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f), y = from.y + S(24);
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    WriteLine(list, kStrong, {from.x + S(20), y}, Paint(kText), words::Translate("TEXTURE REPLACEMENT"),
              width - S(100));
    Toggle(list, a.id, {a.to.x - S(18), y}, app::Get().custom_textures, lit);
    Focus(list, a, S(8));
    if (a.clicked) {
        app::Get().custom_textures ^= true;
        app::Save();
    }
    return S(48 + 12);
}

void About(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    std::vector<Pack>& packs = texture_packs::All();
    auto found = std::ranges::find(packs, g.chosen, &Pack::folder);
    float x = from.x + S(24), y = from.y, wide = size.x - S(48);
    if (found == packs.end()) {
        Write(list, kTab, {x, y + S(22)}, Paint(kText), words::Get(words::PacksHow));
        Write(list, kBody, {x, y + S(54)}, Paint(kDim), words::Get(words::PacksHowText), wide);
        return;
    }
    const Pack& pack = *found;
    const float foot = from.y + size.y - S(56);
    cover::Picture picture = cover::Get(texture_packs::Of(pack) / "cover.png");
    if (!picture.shape) picture = cover::Get(texture_packs::Of(pack) / "cover.jpg");
    if (picture.shape) {
        const float high = std::min(size.x * 9 / 16, size.y * 0.42f), shape = size.x / high;
        // as much of it as fills the place
        ImVec2 cut = picture.shape > shape ? ImVec2((1 - shape / picture.shape) / 2, 0)
                                           : ImVec2(0, (1 - picture.shape / shape) / 2);
        list->AddImageRounded(picture.id, from, {from.x + size.x, from.y + high}, cut, {1 - cut.x, 1 - cut.y},
                              Paint({1, 1, 1, 1}), S(10), ImDrawFlags_RoundCornersTop);
        y += high - S(6);
    }
    WriteLine(list, kHeading, {x, y + S(36)}, Paint(kText), pack.name, wide);
    y += S(60);
    const std::string facts = Facts(pack);
    Write(list, kSmall, {x, y}, Paint(pack.there ? kAmber : kRed), facts, wide);
    y += Measure(kSmall, facts, wide).y + S(12);
    if (pack_count::Count count; pack.on && pack_count::Get(pack.folder, count) && count.hidden) {
        const std::string text = words::With(words::PackHidden, std::to_string(count.hidden));
        Write(list, kSmall, {x, y}, Paint(kDim), text, wide);
        y += Measure(kSmall, text, wide).y + S(12);
    }
    if (pack.linked) {
        const std::string text =
            std::string(words::Get(words::PackLinked)) + "\n" + paths::Utf8(texture_packs::Of(pack));
        Write(list, kSmall, {x, y}, Paint(kDim), text, wide);
        y += Measure(kSmall, text, wide).y + S(12);
    }
    list->PushClipRect({from.x, y}, {from.x + size.x, foot - S(8)}, true);
    Write(list, kBody, {x, y}, Paint(kDim), pack.text, wide);
    list->PopClipRect();
    const float half = (wide - S(10)) / 2;
    if (Button("##show", {x, foot}, {half, S(38)}, words::Get(words::PackShow), Look::Plain, pack.there))
        files::Show(texture_packs::Of(pack));
    if (pack.linked || !pack.there) {  // the list forgets it, the files stay
        if (Button("##unlist", {x + half + S(10), foot}, {half, S(38)}, words::Get(words::Unlist), Look::Plain)) {
            cover::Forget();
            packs.erase(found);
            g.chosen.clear();
            LookAgain();
        }
        return;
    }
    if (Button("##remove", {x + half + S(10), foot}, {half, S(38)},
               words::Get(g.sure ? words::DeleteSure : words::PackRemove), g.sure ? Look::Main : Look::Plain)) {
        if (std::exchange(g.sure, !g.sure)) {
            cover::Forget();
            files::Recycle(texture_packs::Of(pack));
            g.chosen.clear();
            LookAgain();
        }
    }
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    const pack_install::Came came = pack_install::TakeInstalled();
    if (came.way == pack_install::Way::Link) texture_packs::Link(came.folder);
    const int folders = folders_section::Changes();
    if (!came.folder.empty() || std::exchange(g.folders, folders) != folders) g.looked = false;
    if (!std::exchange(g.looked, true)) LookAgain();
    if (!came.folder.empty())
        for (const Pack& pack : texture_packs::All())
            if (paths::Same(texture_packs::Of(pack), came.folder)) g.chosen = pack.folder;
    const float side = from.x + S(kListWidth + 20), left = S(kListWidth);
    const float top = Master(from, left - S(12));
    const ImVec2 rows{from.x, from.y + top}, room{left, size.y - top - S(foot::kHeight)};
    if (texture_packs::All().empty())
        Empty(rows, room);
    else
        Rows(rows, room);
    Foot({from.x, from.y + size.y - S(50)}, left);
    About({side, from.y}, {size.x - S(kListWidth + 20), size.y});
}

bool Take(const std::filesystem::path& dropped) {
    std::error_code ec;
    if (std::filesystem::is_directory(dropped, ec)) {
        folder_question::Ask(folder_question::Kind::Textures, dropped);
        return true;
    }
    if (dropped.extension() != L".zip" && dropped.extension() != L".ZIP") return false;
    pack_install::Add(dropped, pack_install::Way::Copy);
    return true;
}

void Stop() {
    cover::Forget();
    g = {};
}

}  // namespace launcher::packs_section
