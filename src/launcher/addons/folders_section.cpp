#include "launcher/addons/folders_section.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "common/addon_folders.h"
#include "common/paths.h"
#include "launcher/files.h"
#include "launcher/ui.h"
#include "launcher/words.h"

using namespace launcher::ui;
using addon_folders::Folder;

namespace launcher::folders_section {

namespace {

constexpr float kRow = 66, kGap = 6, kListWidth = 640;

struct State {
    size_t chosen = 0;
    bool changed = false;
    double looked = -1e9;        // the clock's seconds
    std::vector<uint64_t> room;  // free bytes, of each folder
};
State g;

// drives come and go
void Look() {
    if (ImGui::GetTime() < g.looked + 2) return;
    g.looked = ImGui::GetTime();
    std::vector<bool> before, after;
    for (const Folder& f : addon_folders::All()) before.push_back(f.there);
    addon_folders::Look();
    for (const Folder& f : addon_folders::All()) after.push_back(f.there);
    g.changed |= before != after;
    g.room.clear();
    for (const Folder& f : addon_folders::All()) {
        std::error_code ec;
        std::filesystem::path at = f.path;
        while (!std::filesystem::exists(at, ec) && at.has_relative_path()) at = at.parent_path();
        const std::filesystem::space_info space = std::filesystem::space(at, ec);
        g.room.push_back(ec ? 0 : space.available);
    }
}

void LookNow() {
    g.looked = -1e9;
    g.changed = true;
}

void Row(ImDrawList* list, size_t at, ImVec2 from, float width) {
    const Folder& folder = addon_folders::All()[at];
    ImGui::PushID(int(at));
    ImGui::SetNextItemAllowOverlap();
    Area a = Touch("##folder", from, {width, S(kRow)});
    const bool shown = at == g.chosen, into = at == addon_folders::Into();
    const float lit = Ease(a.id, a.Lit() ? 1.0f : shown ? 0.55f : 0.0f, 16), y = (a.from.y + a.to.y) / 2;
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    if (shown) list->AddRectFilled({a.from.x, y - S(16)}, {a.from.x + S(3), y + S(16)}, Paint(kAmber), S(2));
    const std::string path = paths::Utf8(folder.path);
    const float room = width - S(250);
    WriteLine(list, kStrong, {a.from.x + S(22), y - S(11)}, Paint(kText, folder.there ? 1 : 0.45f),
              at ? path : words::Get(words::FolderGame), room);
    std::string free = words::Get(words::FolderFree);
    free.replace(free.find('#'), 1, Bytes(at < g.room.size() ? g.room[at] : 0));
    WriteLine(list, kSmall, {a.from.x + S(22), y + S(12)}, Paint(folder.there ? kDim : kRed),
              folder.there ? free : words::Get(words::FolderAway), room);
    Focus(list, a, S(8));
    if (a.clicked || a.focused) g.chosen = at;
    ImGui::BeginDisabled(!folder.there);
    Area t = Touch("##into", {a.to.x - S(210), y - S(18)}, S(196, 36));
    ImGui::EndDisabled();
    const float over = Ease(t.id, t.Lit() ? 1.0f : 0.0f), on = Ease(t.id + 1, into ? 1.0f : 0.0f);
    const ImVec2 dot{t.to.x - S(16), y};
    list->AddCircle(dot, S(9), Paint(Mix(Mix(kFaint, kText, over), kAmber, on)), 32, S(2));
    list->AddCircleFilled(dot, S(5) * on, Paint(kAmber), 32);
    const std::string label = words::Get(words::FolderInto);
    const float wide = std::min(Measure(kSmall, label).x, S(160));
    WriteLine(list, kSmall, {dot.x - S(18) - wide, y}, Paint(Mix(kDim, kText, std::max(over, on))), label, S(160));
    Focus(list, t, S(8));
    if (t.clicked) addon_folders::SetInto(at);
    ImGui::PopID();
}

void About(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    const float x = from.x + S(24), wide = size.x - S(48), foot = from.y + size.y - S(56);
    const std::string path = paths::Utf8(addon_folders::All()[g.chosen].path);
    Write(list, kTab, {x, from.y + S(22)}, Paint(kText), words::Get(words::AddonFolders));
    Write(list, kSmall, {x, from.y + S(54)}, Paint(kAmber), path, wide);
    const float y = from.y + S(66) + Measure(kSmall, path, wide).y;
    Write(list, kBody, {x, y}, Paint(kDim), words::Get(words::FoldersText), wide);
    const float half = (wide - S(10)) / 2;
    if (Button("##show", {x, foot}, {half, S(38)}, words::Get(words::PackShow), Look::Plain,
               addon_folders::All()[g.chosen].there))
        files::Show(addon_folders::All()[g.chosen].path);
    if (Button("##remove", {x + half + S(10), foot}, {half, S(38)}, words::Get(words::Unlist), Look::Plain,
               g.chosen > 0)) {
        addon_folders::Remove(std::exchange(g.chosen, 0));
        LookNow();
    }
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    Look();
    g.chosen = std::min(g.chosen, addon_folders::All().size() - 1);
    const ImVec2 room{S(kListWidth), size.y - S(62)};
    ImGui::SetCursorScreenPos(from);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        "##folders", room, ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float whole = float(addon_folders::All().size()) * S(kRow + kGap) + S(4);
    Scroll(std::max(whole - room.y, 0.0f));
    const float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);
    for (size_t i = 0; i < addon_folders::All().size(); i++)
        Row(ImGui::GetWindowDrawList(), i, {from.x + S(2), top + S(kRow + kGap) * float(i)}, room.x - S(14));
    ImGui::SetCursorScreenPos({from.x, top + whole - S(4)});
    ImGui::Dummy({1, 1});
    ScrollBar(from, room, whole);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (Button("##add", {from.x, from.y + size.y - S(50)}, {S(kListWidth - 12), S(42)}, words::Get(words::FolderAdd),
               Look::Main)) {
        for (std::filesystem::path& path : files::Choose(files::Kind::Folder)) addon_folders::Add(std::move(path));
        LookNow();
    }
    About({from.x + S(kListWidth + 20), from.y}, {size.x - S(kListWidth + 20), size.y});
}

bool TakeChanged() { return std::exchange(g.changed, false); }

}  // namespace launcher::folders_section
