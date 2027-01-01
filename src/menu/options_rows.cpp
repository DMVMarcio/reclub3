#include "menu/options_rows.h"

#include <algorithm>
#include <functional>
#include <optional>

#include "common/ray_tracing.h"
#include "common/frame_generation.h"
#include "common/upscaling.h"
#include "menu/menu_text.h"
#include "menu/option_list.h"

using menu_text::Translate;
using option_list::Page;

namespace options_rows {

namespace {

// The first page. A list of the game shows twelve rows; past them it scrolls, and its arrow covers the first one's text,
// so no page has more.
struct Item {
    const char* title;
    std::optional<Page> page;  // none for the controller's screen
};
constexpr Item kItems[] = {{"VIDEO SETTINGS", Page::Video},
                           {"GRAPHICS", Page::Graphics},
                           {"LIGHTING", Page::Light},
                           {"LIGHT AND COLOUR", Page::Colour},
                           {"SURFACES AND STREET", Page::Surfaces},
                           {"RAY TRACING", Page::Rays},
                           {"EFFECTS", Page::Effects},
                           {"WEATHER AND NATURE", Page::Weather},
                           {"LENS AND CAMERA", Page::Lens},
                           {"RACE DISPLAY", Page::Display},
                           {"CONTROLS", std::nullopt},
                           {"GENERAL", Page::General}};
const Item* g_page = nullptr;    // the page shown, or none for the first
const Item* g_opened = nullptr;  // the row of the first page that the player comes back to

// what could run when the rows were made
uint32_t g_upscaling = 0;
bool g_rays = false;
uint32_t g_frames = 0;  // what frame generation can do
uint32_t FramesOffered() {
    using namespace frame_generation;
    return g_available | uint32_t(g_dlss) << 1 | Most() << 2;
}

struct Entry {
    Row row;
    std::function<void(int step)> step;
    std::function<Then()> pick;
};

// "Label: value". The list has no room for what the panel adds in brackets: "1: 1920x1080 (PRIMARY)"
void Add(std::vector<Entry>& out, Page page) {
    for (option_list::Option& o : option_list::List(page)) {
        std::u16string text = Translate(o.label) + u": " + Translate(o.value.substr(0, o.value.find(" (")));
        if (o.restart) text += u" (" + Translate("RESTART") + u")";
        out.push_back({{text, false}, std::move(o.step), nullptr});
    }
}

bool Shown(const Item& item) { return item.page != Page::Rays || ray_tracing::g_available; }

std::vector<Entry> Entries() {
    std::vector<Entry> out;
    if (g_page) {
        Add(out, *g_page->page);
        return out;
    }
    for (const Item& item : kItems) {
        if (!Shown(item)) continue;
        out.push_back({{Translate(item.title), true}, nullptr, [&item] {
                           g_opened = &item;
                           if (!item.page) return Then::Controls;
                           g_page = &item;
                           return Then::NewPage;
                       }});
    }
    return out;
}

}  // namespace

void Open() { g_page = g_opened = nullptr; }

std::u16string Title() { return Translate(g_page ? g_page->title : "PC OPTIONS"); }

std::vector<Row> Rows() {
    g_upscaling = upscaling::Usable();
    g_rays = ray_tracing::g_available;
    g_frames = FramesOffered();
    std::vector<Row> out;
    for (const Entry& e : Entries()) out.push_back(e.row);
    return out;
}

// a new renderer starts some frames after it is chosen, and only then it is known what it can run
bool Stale() {
    return g_upscaling != upscaling::Usable() || g_rays != ray_tracing::g_available || g_frames != FramesOffered();
}

Then Pick(size_t row) {
    std::vector<Entry> entries = Entries();
    return row < entries.size() && entries[row].pick ? entries[row].pick() : Then::Stay;
}

void Step(size_t row, int step) {
    std::vector<Entry> entries = Entries();
    if (row < entries.size() && entries[row].step) entries[row].step(step);
}

bool Back() {
    if (!g_page) return false;
    g_page = nullptr;
    return true;
}

size_t Selected() {
    if (g_page || !g_opened) return 0;
    return size_t(std::count_if(kItems, g_opened, Shown));
}

}  // namespace options_rows
