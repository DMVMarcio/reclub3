#include "launcher/addons/packs_section.h"

#include <algorithm>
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
#include "launcher/addons/rows.h"
#include "launcher/addons/source.h"
#include "menu/ui.h"
#include "launcher/words.h"

using namespace ui;
using texture_packs::Pack;

namespace launcher::packs_section {

namespace {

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

void Rows(ImVec2 from, ImVec2 size) {
    std::vector<Pack>& packs = texture_packs::All();
    std::vector<rows::Row> all;
    for (const Pack& pack : packs) all.push_back({pack.folder, pack.name, Facts(pack), pack.on, pack.there});
    if (!rows::Apply(rows::Draw("##packs", from, size, all, g.chosen, g.sure), packs)) return;
    texture_packs::Changed();
    pack_count::Sort();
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
    const float side = from.x + S(rows::kListWidth + 20), left = S(rows::kListWidth);
    const float top = Master(from, left - S(12));
    const ImVec2 place{from.x, from.y + top}, room{left, size.y - top - S(foot::kHeight)};
    if (texture_packs::All().empty())
        rows::Empty(place, room, words::Get(words::PacksNone), words::Get(words::PacksNoneText));
    else
        Rows(place, room);
    Foot({from.x, from.y + size.y - S(50)}, left);
    About({side, from.y}, {size.x - S(rows::kListWidth + 20), size.y});
}

bool Take(const std::filesystem::path& dropped) {
    std::error_code ec;
    if (std::filesystem::is_directory(dropped, ec)) {
        folder_question::Ask(folder_question::Kind::Textures, dropped);
        return true;
    }
    if (!source::IsZip(dropped)) return false;
    pack_install::Add(dropped, pack_install::Way::Copy);
    return true;
}

void Stop() {
    cover::Forget();
    g = {};
}

}  // namespace launcher::packs_section
