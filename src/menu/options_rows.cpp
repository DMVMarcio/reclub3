#include "menu/options_rows.h"

#include <functional>

#include "common/ray_tracing.h"
#include "common/upscaling.h"
#include "menu/menu_text.h"
#include "menu/option_list.h"

using menu_text::Translate;

namespace options_rows {

namespace {

enum class PageId { First, Video, Graphics, Light, Effects, Display, General };
PageId g_page = PageId::First;
enum FirstRow : size_t {
    kVideo,
    kGraphics,
    kLight,
    kEffects,
    kDisplay,
    kControls,
    kGeneral
};  // where the player comes back to
size_t g_selected = 0;
// what could run when the rows were made
uint32_t g_upscaling = 0;
bool g_rays = false;

struct Entry {
    Row row;
    std::function<void(int step)> step;
    std::function<Then()> pick;
};

// "Label: value". The list has no room for what the panel adds in brackets: "1: 1920x1080 (PRIMARY)"
void Add(std::vector<Entry>& out, option_list::Page page) {
    for (option_list::Option& o : option_list::List(page)) {
        std::u16string text = Translate(o.label) + u": " + Translate(o.value.substr(0, o.value.find(" (")));
        if (o.restart) text += u" (" + Translate("RESTART") + u")";
        out.push_back({{text, false}, std::move(o.step), nullptr});
    }
}

Entry PageEntry(const char* title, PageId page) {
    return {{Translate(title), true}, nullptr, [page] {
                g_page = page;
                g_selected = 0;
                return Then::NewPage;
            }};
}

std::vector<Entry> Entries() {
    std::vector<Entry> out;
    switch (g_page) {
        case PageId::First:
            out.push_back(PageEntry("VIDEO SETTINGS", PageId::Video));
            out.push_back(PageEntry("GRAPHICS", PageId::Graphics));
            out.push_back(PageEntry("LIGHTING", PageId::Light));
            out.push_back(PageEntry("EFFECTS", PageId::Effects));
            out.push_back(PageEntry("RACE DISPLAY", PageId::Display));
            out.push_back({{Translate("CONTROLS"), true}, nullptr, [] {
                               g_selected = kControls;
                               return Then::Controls;
                           }});
            out.push_back(PageEntry("GENERAL", PageId::General));
            break;
        // a list shows twelve rows; past them it scrolls, and its arrow covers the first one's text
        case PageId::Video:
            Add(out, option_list::Page::Video);
            break;
        case PageId::Graphics:
            Add(out, option_list::Page::Graphics);
            break;
        case PageId::Light:
            Add(out, option_list::Page::Light);
            Add(out, option_list::Page::Rays);
            break;
        case PageId::Effects:
            Add(out, option_list::Page::Effects);
            break;
        case PageId::Display:
            Add(out, option_list::Page::Display);
            break;
        case PageId::General:
            Add(out, option_list::Page::General);
            break;
    }
    return out;
}

}  // namespace

void Open() {
    g_page = PageId::First;
    g_selected = 0;
}

std::u16string Title() {
    switch (g_page) {
        case PageId::Video:
            return Translate("VIDEO SETTINGS");
        case PageId::Graphics:
            return Translate("GRAPHICS");
        case PageId::Light:
            return Translate("LIGHTING");
        case PageId::Effects:
            return Translate("EFFECTS");
        case PageId::Display:
            return Translate("RACE DISPLAY");
        case PageId::General:
            return Translate("GENERAL");
        default:
            return Translate("PC OPTIONS");
    }
}

std::vector<Row> Rows() {
    g_upscaling = upscaling::Usable();
    g_rays = ray_tracing::g_available;
    std::vector<Row> out;
    for (const Entry& e : Entries()) out.push_back(e.row);
    return out;
}

// a new renderer starts some frames after it is chosen, and only then it is known what it can run
bool Stale() { return g_upscaling != upscaling::Usable() || g_rays != ray_tracing::g_available; }

Then Pick(size_t row) {
    std::vector<Entry> entries = Entries();
    return row < entries.size() && entries[row].pick ? entries[row].pick() : Then::Stay;
}

void Step(size_t row, int step) {
    std::vector<Entry> entries = Entries();
    if (row < entries.size() && entries[row].step) entries[row].step(step);
}

bool Back() {
    if (g_page == PageId::First) return false;
    switch (g_page) {
        case PageId::Video:
            g_selected = kVideo;
            break;
        case PageId::Graphics:
            g_selected = kGraphics;
            break;
        case PageId::Light:
            g_selected = kLight;
            break;
        case PageId::Effects:
            g_selected = kEffects;
            break;
        case PageId::Display:
            g_selected = kDisplay;
            break;
        default:
            g_selected = kGeneral;
    }
    g_page = PageId::First;
    return true;
}

size_t Selected() { return g_selected; }

}  // namespace options_rows
