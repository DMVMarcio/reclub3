#include "launcher/addons/music_section.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/music/library.h"
#include "common/music/song_file.h"
#include "common/music/song_tags.h"
#include "common/paths.h"
#include "launcher/addons/folder_question.h"
#include "launcher/addons/folders_section.h"
#include "launcher/addons/foot.h"
#include "launcher/addons/music_install.h"
#include "launcher/files.h"
#include "launcher/ui.h"
#include "launcher/window.h"
#include "launcher/words.h"

using namespace launcher::ui;
using music_library::Station;

namespace launcher::music_section {

namespace {

constexpr float kRow = 66, kGap = 6, kListWidth = 640, kSong = 44;

struct State {
    bool looked = false, front = true;
    int folders = 0;     // folders_section::Changes() at the last look
    std::string chosen;  // the folder of the station the panel tells about
    bool sure = false;   // asked once about removing it
};
State g;

void LookAgain() {
    music_library::Look();
    app::Save();
}

size_t Playing(const Station& station) {
    return size_t(std::ranges::count_if(station.songs, [&](const std::filesystem::path& song) {
        return !station.left_out.contains(paths::Utf8(song));
    }));
}

std::string Facts(const Station& station) {
    if (!station.there) return words::Get(words::PackAway);
    const size_t all = station.songs.size(), on = Playing(station);
    return words::With(words::SongsCount,
                       on == all ? std::to_string(all) : std::to_string(on) + " / " + std::to_string(all));
}

bool Row(const Station& station, ImVec2 from, float width) {  // true: switched
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::PushID(station.folder.c_str());
    ImGui::SetNextItemAllowOverlap();
    Area a = Touch("##station", from, {width, S(kRow)});
    const bool shown = station.folder == g.chosen;
    const float lit = Ease(a.id, a.Lit() ? 1.0f : shown ? 0.55f : 0.0f, 16);
    const float on = Ease(a.id + 3, station.on ? 1.0f : 0.45f), y = (a.from.y + a.to.y) / 2, right = a.to.x - S(18);
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    if (shown) list->AddRectFilled({a.from.x, y - S(16)}, {a.from.x + S(3), y + S(16)}, Paint(kAmber), S(2));
    const float room = width - S(120);
    WriteLine(list, kStrong, {a.from.x + S(22), y - S(11)}, Paint(kText, on), station.name, room);
    WriteLine(list, kSmall, {a.from.x + S(22), y + S(12)}, Paint(station.there ? kDim : kRed, on), Facts(station),
              room);
    Focus(list, a, S(8));
    if (a.clicked || a.focused) {
        if (g.chosen != station.folder) g.sure = false;
        g.chosen = station.folder;
    }
    Area t = Touch("##on", {right - S(50), y - S(18)}, S(56, 36));
    Toggle(list, t.id, {right, y}, station.on, Ease(t.id, t.Lit() ? 1.0f : 0.0f));
    Focus(list, t, S(16));
    ImGui::PopID();
    return t.clicked;
}

// a list in a window of its own, of rows this high; only those in sight are drawn
template <class Draw>
void Rows(const char* id, ImVec2 from, ImVec2 size, size_t count, float each, Draw draw) {
    ImGui::SetCursorScreenPos(from);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        id, size, ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float whole = float(count) * each + S(4);
    Scroll(std::max(whole - size.y, 0.0f));
    const float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);
    // one more on either side, for the keyboard to go on to
    const size_t first = size_t(std::max((from.y - top) / each - 1, 0.0f));
    const size_t last = std::min(count, size_t(std::max((from.y + size.y - top) / each, 0.0f)) + 2);
    for (size_t i = first; i < last; i++) draw(i, ImVec2(from.x + S(2), top + each * float(i)), size.x - S(14));
    ImGui::SetCursorScreenPos({from.x, top + whole - S(4)});
    ImGui::Dummy({1, 1});
    ScrollBar(from, size, whole);
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void Stations(ImVec2 from, ImVec2 size) {
    std::vector<Station>& all = music_library::All();
    Station* switched = nullptr;
    Rows("##stations", from, size, all.size(), S(kRow + kGap), [&](size_t i, ImVec2 at, float width) {
        if (Row(all[i], at, width)) switched = &all[i];
    });
    if (!switched) return;
    switched->on ^= true;
    app::Save();
}

void Empty(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    size.x -= S(12);
    list->AddRectFilled(from, from + size, Paint(kPanel), S(10));
    list->AddRect(from, from + size, Paint(kLine), S(10));
    const float middle = from.x + size.x / 2, y = from.y + size.y / 2;
    WriteWrapped(list, kHeading, {middle, y - S(52)}, Paint(kText), words::Get(words::SongsNone), size.x - S(80));
    WriteWrapped(list, kBody, {middle, y - S(6)}, Paint(kDim), words::Get(words::SongsNoneText), size.x - S(120));
}

void Foot(ImVec2 from, float width) {
    const music_install::State now = music_install::Now();
    width -= S(12);
    if (music_install::Busy()) {
        if (foot::Installing(from, width, now.name, now.done, now.whole)) music_install::Cancel();
        return;
    }
    if (now.fault != music_install::Fault::None) {
        const words::Word fault = now.fault == music_install::Fault::NoSongs  ? words::SongsFaultNone
                                  : now.fault == music_install::Fault::NoRoom ? words::PackFaultRoom
                                                                              : words::SongsFault;
        if (foot::Fault(from, width, words::Get(fault))) music_install::Dismiss();
        return;
    }
    const float each = (width - S(20)) / 3;
    if (Button("##songs", from, {each, S(42)}, words::Get(words::SongsAdd), Look::Main))
        for (const std::filesystem::path& path : files::Choose(files::Kind::Music)) music_install::Add(path, false);
    if (Button("##folder", {from.x + each + S(10), from.y}, {each, S(42)}, words::Get(words::PackFromFolder),
               Look::Plain))
        for (const std::filesystem::path& path : files::Choose(files::Kind::Folder))
            folder_question::Ask(folder_question::Kind::Music, path);
    if (Button("##open", {from.x + (each + S(10)) * 2, from.y}, {each, S(42)}, words::Get(words::SongsFolder),
               Look::Quiet))
        files::Show(music_library::Into());
}

// whether they also play among the game's own
float Mixed(ImVec2 from, float width) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Area a = Touch("##mixed", from, {width, S(48)});
    const float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f), y = from.y + S(24);
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    WriteLine(list, kStrong, {from.x + S(20), y}, Paint(kText), words::Get(words::SongsMixed), width - S(100));
    Toggle(list, a.id, {a.to.x - S(18), y}, music_library::g_mixed, lit);
    Focus(list, a, S(8));
    if (a.clicked) {
        music_library::g_mixed ^= true;
        app::Save();
    }
    return S(48 + 12);
}

void Song(Station& station, size_t at, ImVec2 from, float width) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const std::filesystem::path& song = station.songs[at];
    const std::string key = paths::Utf8(song);
    const bool plays = !station.left_out.contains(key);
    song_tags::Tags tags;
    song_tags::Get(music_library::Of(station) / song, tags);
    ImGui::PushID(int(at));
    Area a = Touch("##song", from, {width, S(kSong - 2)});
    const float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f, 16), y = (a.from.y + a.to.y) / 2, right = a.to.x - S(8);
    const float on = plays ? 1.0f : 0.45f, room = width - S(80), x = a.from.x + S(8);
    list->AddRectFilled(a.from, a.to, Paint({1, 1, 1, 0.07f * lit}), S(6));
    const float line = tags.artist.empty() ? y : y - S(9);
    WriteLine(list, kBody, {x, line}, Paint(kText, on), paths::Utf8(tags.title), room);
    if (!tags.artist.empty()) WriteLine(list, kSmall, {x, y + S(9)}, Paint(kDim, on), paths::Utf8(tags.artist), room);
    Toggle(list, a.id, {right, y}, plays, lit);
    Focus(list, a, S(6));
    ImGui::PopID();
    if (!a.clicked) return;
    if (plays)
        station.left_out.insert(key);
    else
        station.left_out.erase(key);
    app::Save();
}

void About(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    std::vector<Station>& all = music_library::All();
    const auto found = std::ranges::find(all, g.chosen, &Station::folder);
    const float x = from.x + S(24), wide = size.x - S(48);
    if (found == all.end()) {
        Write(list, kTab, {x, from.y + S(22)}, Paint(kText), words::Get(words::SongsHow));
        Write(list, kBody, {x, from.y + S(54)}, Paint(kDim), words::Get(words::SongsHowText), wide);
        return;
    }
    Station& station = *found;
    const float foot = from.y + size.y - S(56);
    WriteLine(list, kHeading, {x, from.y + S(36)}, Paint(kText), station.name, wide);
    float y = from.y + S(60);
    const std::string where = paths::Utf8(music_library::Of(station));
    Write(list, kSmall, {x, y}, Paint(station.there ? kDim : kRed), station.there ? where : Facts(station), wide);
    y += Measure(kSmall, where, wide).y + S(12);
    Rows("##of", {x - S(8), y}, {wide + S(20), foot - S(10) - y}, station.songs.size(), S(kSong),
         [&](size_t i, ImVec2 at, float width) { Song(station, i, at, width); });
    const float half = (wide - S(10)) / 2;
    if (Button("##show", {x, foot}, {half, S(38)}, words::Get(words::PackShow), Look::Plain, station.there))
        files::Show(music_library::Of(station));
    const ImVec2 beside{x + half + S(10), foot};
    if (station.linked || !station.there) {  // the list forgets it, the files stay
        if (!Button("##unlist", beside, {half, S(38)}, words::Get(words::Unlist), Look::Plain)) return;
        all.erase(found);
    } else {
        // the folder of the loose songs holds the other stations too
        if (!Button("##remove", beside, {half, S(38)}, words::Get(g.sure ? words::DeleteSure : words::PackRemove),
                    g.sure ? Look::Main : Look::Plain, !music_library::Loose(station)) ||
            !std::exchange(g.sure, !g.sure))
            return;
        files::Recycle(music_library::Of(station));
    }
    g.chosen.clear();
    LookAgain();
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    const music_install::Came came = music_install::TakeInstalled();
    if (came.linked) music_library::Link(came.folder);
    // songs may also have been put into the folder by hand, in another window
    const bool front = window::InFront();
    const int folders = folders_section::Changes();
    if (!came.folder.empty() || std::exchange(g.folders, folders) != folders || (front && !g.front)) g.looked = false;
    g.front = front;
    if (!std::exchange(g.looked, true)) LookAgain();
    if (!came.folder.empty())
        for (const Station& station : music_library::All())
            if (paths::Same(music_library::Of(station), came.folder)) g.chosen = station.folder;
    const float side = S(kListWidth + 20), left = S(kListWidth);
    const float top = Mixed(from, left - S(12));
    const ImVec2 rows{from.x, from.y + top}, room{left, size.y - top - S(foot::kHeight)};
    if (music_library::All().empty())
        Empty(rows, room);
    else
        Stations(rows, room);
    Foot({from.x, from.y + size.y - S(50)}, left);
    About({from.x + side, from.y}, {size.x - side, size.y});
}

bool Take(const std::filesystem::path& dropped) {
    std::error_code ec;
    if (std::filesystem::is_directory(dropped, ec)) {
        if (!music_install::Holds(dropped)) return false;
        folder_question::Ask(folder_question::Kind::Music, dropped);
        return true;
    }
    if (!song_file::IsSong(dropped)) return false;
    music_install::Add(dropped, false);
    return true;
}

void Stop() { g = {}; }

}  // namespace launcher::music_section
