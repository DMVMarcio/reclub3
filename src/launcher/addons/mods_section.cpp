#include "launcher/addons/mods_section.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "common/mods.h"
#include "common/paths.h"
#include "launcher/addons/foot.h"
#include "launcher/addons/mod_install.h"
#include "launcher/addons/rows.h"
#include "launcher/addons/source.h"
#include "launcher/files.h"
#include "launcher/words.h"
#include "menu/ui.h"

using namespace ui;
using mods::Mod;

namespace launcher::mods_section {

namespace {

struct State {
    bool looked = false;
    std::string chosen;  // the folder of the mod the panel tells about
    bool sure = false;   // asked once about removing it
};
State g;

void LookAgain() {
    mods::Look();
    mods::Changed();
}

// what is known about it in a line: who made it, its version, how much it is
std::string Facts(const Mod& mod) {
    if (!mod.there) return words::Get(words::PackAway);
    std::string out;
    for (const std::string& part :
         {mod.author, mod.version, words::With(words::ModFiles, std::to_string(mod.count)), Bytes(mod.bytes)})
        if (!part.empty()) out += (out.empty() ? "" : "  \xC2\xB7  ") + part;
    return out;
}

// what it changes in the game, and what of it does not work here
std::string Holds(const Mod& mod) {
    std::string out;
    auto add = [&](const std::string& line) { out += (out.empty() ? "" : "\n\n") + line; };
    if (mod.has.files) add(words::Get(words::ModHasFiles));
    if (mod.has.textures) add(words::Get(words::ModHasTextures));
    if (mod.has.scripts) add(words::Get(mod.has.memory ? words::ModHasFreeScripts : words::ModHasScripts));
    if (mod.has.ps2_models > mod.failed)
        add(words::With(words::ModHasModels, std::to_string(mod.has.ps2_models - mod.failed)));
    if (mod.failed) add(words::With(words::ModModelsFailed, std::to_string(mod.failed)));
    if (!mod.has.ps2_files.empty()) {
        std::string endings;
        for (const std::string& one : mod.has.ps2_files) endings += (endings.empty() ? "" : ", ") + one;
        add(words::With(words::ModHasPs2, endings));
    }
    if (!mod.has.Any()) add(words::Get(words::ModHasNothing));
    return out;
}

void Rows(ImVec2 from, ImVec2 size) {
    std::vector<rows::Row> all;
    for (const Mod& mod : mods::All()) all.push_back({mod.folder, mod.name, Facts(mod), mod.on, mod.there});
    if (rows::Apply(rows::Draw("##mods", from, size, all, g.chosen, g.sure), mods::All())) mods::Changed();
}

void Foot(ImVec2 from, float width) {
    const mod_install::State now = mod_install::Now();
    width -= S(12);
    if (mod_install::Busy()) {
        if (foot::Installing(from, width, now.name, now.done, now.whole)) mod_install::Cancel();
        return;
    }
    if (now.fault != mod_install::Fault::None) {
        constexpr words::Word kFaults[] = {words::PackFault, words::PackFault, words::ModFaultNothing,
                                           words::PackFaultRoom, words::ModFaultWrite};
        if (foot::Fault(from, width, words::Get(kFaults[size_t(now.fault)]))) mod_install::Dismiss();
        return;
    }
    const float each = (width - S(20)) / 3;
    if (Button("##zip", from, {each, S(42)}, words::Get(words::PackFromZip), Look::Main))
        for (const std::filesystem::path& path : files::Choose(files::Kind::Zip)) mod_install::Add(path);
    if (Button("##folder", {from.x + each + S(10), from.y}, {each, S(42)}, words::Get(words::PackFromFolder),
               Look::Plain))
        for (const std::filesystem::path& path : files::Choose(files::Kind::Folder)) mod_install::Add(path);
    if (Button("##open", {from.x + (each + S(10)) * 2, from.y}, {each, S(42)}, words::Get(words::ModsFolder),
               Look::Quiet))
        files::Show(mods::Into());
}

void About(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    std::vector<Mod>& all = mods::All();
    const auto found = std::ranges::find(all, g.chosen, &Mod::folder);
    const float x = from.x + S(24), wide = size.x - S(48), foot = from.y + size.y - S(56);
    if (found == all.end()) {
        Write(list, kTab, {x, from.y + S(22)}, Paint(kText), words::Get(words::ModsHow));
        Write(list, kBody, {x, from.y + S(54)}, Paint(kDim), words::Get(words::ModsHowText), wide);
        return;
    }
    const Mod mod = *found;  // the buttons below may take it out of the list
    float y = from.y + S(36);
    WriteLine(list, kHeading, {x, y}, Paint(kText), mod.name, wide);
    y += S(24);
    auto write = [&](Face face, const ImVec4& color, const std::string& text) {
        if (text.empty()) return;
        Write(list, face, {x, y}, Paint(color), text, wide);
        y += Measure(face, text, wide).y + S(14);
    };
    list->PushClipRect({from.x, y}, {from.x + size.x, foot - S(8)}, true);
    write(kSmall, mod.there ? kAmber : kRed, Facts(mod));
    if (mod.linked) write(kSmall, kDim, std::string(words::Get(words::PackLinked)) + "\n" + mod.folder);
    write(kBody, kDim, mod.text);
    if (mod.there) write(kBody, kText, Holds(mod));
    list->PopClipRect();
    const float half = (wide - S(10)) / 2;
    if (Button("##show", {x, foot}, {half, S(38)}, words::Get(words::PackShow), Look::Plain, mod.there))
        files::Show(mods::Of(mod));
    const words::Word remove = mod.linked ? words::Unlist : g.sure ? words::DeleteSure : words::PackRemove;
    if (!Button("##remove", {x + half + S(10), foot}, {half, S(38)}, words::Get(remove),
                g.sure ? Look::Main : Look::Plain))
        return;
    if (!mod.linked && !std::exchange(g.sure, true)) return;
    if (mod.linked || files::Recycle(mods::Of(mod))) {
        mods::Forget(mod);
        all.erase(found);
        g.chosen.clear();
    }
    g.sure = false;
    LookAgain();
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    const std::filesystem::path came = mod_install::TakeInstalled();
    if (!came.empty()) g.looked = false;
    if (!std::exchange(g.looked, true)) LookAgain();
    if (!came.empty()) g.chosen = paths::Utf8(came.filename());
    const float left = S(rows::kListWidth);
    const ImVec2 room{left, size.y - S(foot::kHeight)};
    if (mods::All().empty())
        rows::Empty(from, room, words::Get(words::ModsNone), words::Get(words::ModsNoneText));
    else
        Rows(from, room);
    Foot({from.x, from.y + size.y - S(50)}, left);
    About({from.x + S(rows::kListWidth + 20), from.y}, {size.x - S(rows::kListWidth + 20), size.y});
}

bool Take(const std::filesystem::path& dropped) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dropped, ec) && !source::IsZip(dropped)) return false;
    if (!mod_install::Holds(dropped)) return false;
    mod_install::Add(dropped);
    return true;
}

}  // namespace launcher::mods_section
