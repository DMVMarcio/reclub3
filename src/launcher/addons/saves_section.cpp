#include "launcher/addons/saves_section.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "common/paths.h"
#include "launcher/addons/save_packs.h"
#include "launcher/addons/source.h"
#include "launcher/files.h"
#include "launcher/words.h"
#include "menu/ui.h"

using namespace ui;
using launcher::save_packs::Pack;
using launcher::save_packs::Save;

namespace launcher::saves_section {

namespace {

constexpr float kRow = 60, kGap = 6, kPacksWidth = 540;

enum class Sure { No, RemovePack, RemoveSave, Replace };  // what was asked about once

struct State {
    bool looked = false;
    std::vector<Pack> packs;
    std::string pack, save;  // the chosen ones
    char name[64]{};         // of a new pack
    bool copy = false;       // the saves in use into it
    Sure sure = Sure::No;
    std::string notice;
    bool fault = false;
    double until = 0;  // the clock's seconds the notice is there
};
State g;

void Tell(const std::string& text, bool fault = false) {
    g.notice = text;
    g.fault = fault;
    g.until = ImGui::GetTime() + 8;
}

void Tell(const save_packs::Result& result) {
    g.looked = false;
    if (result.fault != save_packs::Fault::None)
        Tell(words::Get(result.fault == save_packs::Fault::NoSaves ? words::SavesFaultNone : words::SavesFaultWrite),
             true);
    else if (result.replaced)
        Tell(words::With(words::SavesReplaced, std::to_string(result.replaced)));
    else
        Tell(words::With(words::SavesCame, std::to_string(result.saves)));
}

const Pack& Chosen() {
    const auto found = std::ranges::find(g.packs, g.pack, &Pack::id);
    return found == g.packs.end() ? g.packs.front() : *found;
}

const Save* ChosenSave(const Pack& pack) {
    const auto found = std::ranges::find(pack.saves, g.save, &Save::id);
    return found == pack.saves.end() ? nullptr : &*found;
}

void Look() {
    g.packs = save_packs::List();
    if (std::ranges::find(g.packs, g.pack, &Pack::id) == g.packs.end()) g.pack = save_packs::InUse();
    const Pack& pack = Chosen();
    if (!ChosenSave(pack)) g.save = pack.saves.empty() ? "" : pack.saves.front().id;
}

std::string NameOf(const Pack& pack) { return pack.id.empty() ? words::Get(words::SavesDefault) : pack.id; }

// true on the second press; the button asks in between
bool Twice(const char* id, ImVec2 from, ImVec2 size, words::Word name, words::Word asks, Sure what, bool can) {
    const bool sure = g.sure == what;
    if (!Button(id, from, size, words::Get(sure ? asks : name), sure ? Look::Main : Look::Plain, can)) return false;
    g.sure = sure ? Sure::No : what;
    return sure;
}

// a row with a name and what is known about it
Area Line(const char* id, ImVec2 from, float width, bool chosen, const std::string& name, const std::string& facts,
          float side) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::SetNextItemAllowOverlap();
    Area a = Touch(id, from, {width, S(kRow)});
    const float lit = Ease(a.id, a.Lit() ? 1.0f : chosen ? 0.55f : 0.0f, 16), y = (a.from.y + a.to.y) / 2;
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    if (chosen) list->AddRectFilled({a.from.x, y - S(15)}, {a.from.x + S(3), y + S(15)}, Paint(kAmber), S(2));
    WriteLine(list, kStrong, {a.from.x + S(18), y - S(10)}, Paint(kText), name, width - S(36) - side);
    WriteLine(list, kSmall, {a.from.x + S(18), y + S(12)}, Paint(kDim), facts, width - S(36) - side);
    Focus(list, a, S(8));
    return a;
}

// rows of this many in a window that scrolls; one draws the row at a place, of a width
template <class One>
void Scrolled(const char* id, ImVec2 from, ImVec2 size, size_t count, One one) {
    ImGui::SetCursorScreenPos(from);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        id, size, ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float whole = float(count) * S(kRow + kGap) + S(4);
    Scroll(std::max(whole - size.y, 0.0f));
    const float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);
    for (size_t i = 0; i < count; i++) {
        ImGui::PushID(int(i));
        one(i, ImVec2{from.x + S(2), top + S(kRow + kGap) * float(i)}, size.x - S(14));
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos({from.x, top + whole - S(4)});
    ImGui::Dummy({1, 1});
    ScrollBar(from, size, whole);
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void PackRow(const Pack& pack, ImVec2 from, float width, const std::string& in_use) {
    const std::string facts =
        words::With(words::SavesCount, std::to_string(pack.saves.size())) + "  \xC2\xB7  " + Bytes(pack.bytes);
    Area a = Line("##pack", from, width, pack.id == g.pack, NameOf(pack), facts, S(110));
    if ((a.clicked || a.focused) && g.pack != pack.id) {
        g.pack = pack.id;
        g.save = pack.saves.empty() ? "" : pack.saves.front().id;
        g.sure = Sure::No;
    }
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float y = (a.from.y + a.to.y) / 2;
    const bool used = pack.id == in_use;
    const std::string label = words::Get(used ? words::SavesInUse : words::SavesUse);
    Area use = Touch("##use", {a.to.x - S(124), y - S(17)}, S(116, 34));
    const float lit = Ease(use.id, use.Lit() ? 1.0f : 0.0f), on = Ease(use.id + 1, used ? 1.0f : 0.0f);
    const ImVec2 dot{use.to.x - S(16), y};
    list->AddCircle(dot, S(8), Paint(Mix(kFaint, kAmber, std::max(lit, on))), 24, S(2));
    if (on > 0.02f) list->AddCircleFilled(dot, S(4.5f) * on, Paint(kAmber), 24);
    const float wide = std::min(Measure(kSmall, label).x, S(80));
    WriteLine(list, kSmall, {dot.x - S(16) - wide, y}, Paint(Mix(kDim, kAmber, std::max(lit, on))), label, S(80));
    Focus(list, use, S(6));
    if (use.clicked && !used) save_packs::Use(pack.id);
}

void NewPack(ImVec2 from, float width) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, {width, S(136)});
    const float x = from.x + S(18), wide = width - S(36);
    Write(list, kSmall, {x, from.y + S(12)}, Paint(kDim), words::Get(words::SavesNew));
    bool make = TextField("##name", {x, from.y + S(36)}, {wide - S(130), S(40)}, g.name, sizeof(g.name));
    make |= Button("##create", {x + wide - S(120), from.y + S(37)}, S(120, 38), words::Get(words::SavesCreate),
                   Look::Main, g.name[0] != 0);
    Area a = Touch("##copy", {x, from.y + S(86)}, {wide, S(40)});
    const float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f);
    WriteLine(list, kSmall, {x, from.y + S(106)}, Paint(Mix(kDim, kText, lit)), words::Get(words::SavesCopyInUse),
              wide - S(70));
    Toggle(list, a.id, {a.to.x, from.y + S(106)}, g.copy, lit);
    Focus(list, a, S(6));
    if (a.clicked) g.copy = !g.copy;
    if (!make || !g.name[0]) return;
    if (const std::string id = save_packs::Create(g.name, g.copy); !id.empty()) {
        g.name[0] = 0;
        g.pack = id;
    } else {
        Tell(words::Get(words::SavesFaultWrite), true);
    }
    g.looked = false;
}

void ExportTo(const Pack& pack, const std::string& save, const std::string& name) {
    const std::filesystem::path to = files::SaveZip(paths::From(name + ".zip").wstring());
    if (to.empty()) return;
    const bool good = save_packs::Export(pack.id, save, to);
    Tell(good ? words::With(words::SavesWent, paths::Utf8(to.filename())) : words::Get(words::SavesFaultWrite), !good);
}

void Packs(ImVec2 from, ImVec2 size) {
    constexpr float kFoot = 136 + 12 + 40 + 8 + 40;
    const float list = size.y - S(kFoot + 12);
    const std::string in_use = save_packs::InUse();
    Scrolled("##packs", from, {size.x, list}, g.packs.size(),
             [&](size_t i, ImVec2 at, float width) { PackRow(g.packs[i], at, width, in_use); });
    const float width = size.x - S(12), half = (width - S(10)) / 2, right = from.x + half + S(10);
    float y = from.y + list + S(12);
    NewPack({from.x, y}, width);
    y += S(136 + 12);
    const Pack& pack = Chosen();
    if (Button("##import", {from.x, y}, {half, S(40)}, words::Get(words::SavesImportPack), Look::Plain))
        for (const std::filesystem::path& path : files::Choose(files::Kind::Zip)) {
            Tell(save_packs::ImportPack(path, g.pack));
        }
    if (Button("##export", {right, y}, {half, S(40)}, words::Get(words::SavesExportPack), Look::Plain,
               !pack.saves.empty()))
        ExportTo(pack, "", pack.id.empty() ? "ReClub 3" : pack.id);
    y += S(48);
    if (Button("##show", {from.x, y}, {half, S(40)}, words::Get(words::PackShow), Look::Plain))
        files::Show(save_packs::Of(pack.id));
    if (Twice("##remove", {right, y}, {half, S(40)}, words::SavesRemovePack, words::DeleteSure, Sure::RemovePack,
              !pack.id.empty())) {
        const bool gone = save_packs::Remove(pack.id);
        Tell(words::Get(gone ? words::SavesBinned : words::SavesFaultWrite), !gone);
        g.looked = false;
    }
}

void Saves(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    const Pack& pack = Chosen();
    const float x = from.x + S(20), wide = size.x - S(40), foot = from.y + size.y - S(142), top = from.y + S(58);
    WriteLine(list, kTab, {x, from.y + S(30)}, Paint(kText), NameOf(pack), wide);
    if (pack.saves.empty())
        Write(list, kBody, {x, top + S(6)}, Paint(kDim), words::Get(words::SavesNone), wide);
    else
        Scrolled("##saves", {x, top}, {wide + S(12), foot - top - S(12)}, pack.saves.size(),
                 [&](size_t i, ImVec2 at, float width) {
                     const Save& save = pack.saves[i];
                     Area a = Line("##save", at, width, save.id == g.save, save.name,
                                   Bytes(save.bytes) + "  \xC2\xB7  " + save.modified, 0);
                     if ((a.clicked || a.focused) && g.save != save.id) {
                         g.save = save.id;
                         g.sure = Sure::No;
                     }
                 });
    const Save* save = ChosenSave(pack);
    const float half = (wide - S(10)) / 2, right = x + half + S(10), second = foot + S(48);
    std::vector<std::filesystem::path> chosen;
    if (Button("##zip", {x, foot}, {half, S(40)}, words::Get(words::SavesFromZip), Look::Plain))
        chosen = files::Choose(files::Kind::Zip);
    if (Button("##folder", {right, foot}, {half, S(40)}, words::Get(words::SavesFromFolder), Look::Plain))
        chosen = files::Choose(files::Kind::Folder);
    save_packs::Result all;
    for (const std::filesystem::path& path : chosen) {
        const save_packs::Result one = save_packs::Import(path, pack.id);
        all = {std::max(all.fault, one.fault), all.saves + one.saves, all.replaced + one.replaced};
    }
    if (!chosen.empty()) Tell(all);

    const float third = (wide - S(20)) / 3, middle = x + third + S(10), last = middle + third + S(10);
    if (Button("##export", {x, second}, {third, S(40)}, words::Get(words::SavesExport), Look::Plain, save != nullptr))
        ExportTo(pack, save->id, save->name);
    const std::string in_use = save_packs::InUse();
    const auto used = std::ranges::find(g.packs, in_use, &Pack::id);
    const bool there = save && used != g.packs.end() && std::ranges::count(used->saves, save->id, &Save::id);
    const bool can = save && pack.id != in_use, asked = g.sure == Sure::Replace;
    const bool pressed =
        there ? Twice("##copy", {middle, second}, {third, S(40)}, words::SavesCopy, words::SavesReplaceSure,
                      Sure::Replace, can)
              : Button("##copy", {middle, second}, {third, S(40)}, words::Get(words::SavesCopy), Look::Plain, can);
    if (pressed && (!there || asked)) Tell(save_packs::Copy(pack.id, save->id, in_use));
    if (Twice("##remove", {last, second}, {third, S(40)}, words::Delete, words::DeleteSure, Sure::RemoveSave,
              save != nullptr)) {
        const bool gone = save_packs::Remove(pack.id, save->id);
        Tell(words::Get(gone ? words::SavesBinned : words::SavesFaultWrite), !gone);
        g.looked = false;
    }
    if (ImGui::GetTime() < g.until)
        WriteLine(list, kSmall, {x, from.y + size.y - S(26)}, Paint(g.fault ? kRed : kAmber), g.notice, wide);
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    if (!std::exchange(g.looked, true)) Look();
    ImGui::PushID("##left");  // both sides have a button of the same name
    Packs(from, {S(kPacksWidth), size.y});
    ImGui::PopID();
    Saves({from.x + S(kPacksWidth + 8), from.y}, {size.x - S(kPacksWidth + 8), size.y});
}

bool Take(const std::filesystem::path& dropped) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dropped, ec) && !source::IsZip(dropped)) return false;
    if (!save_packs::Holds(dropped)) return false;
    Tell(save_packs::ImportPack(dropped, g.pack));
    return true;
}

}  // namespace launcher::saves_section
