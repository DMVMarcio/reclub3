#include "menu/options_rows.h"

#include <algorithm>
#include <functional>
#include <iterator>

#include "app/app.h"
#include "app/panel.h"
#include "common/language.h"
#include "input/keyboard.h"
#include "menu/menu_text.h"

using menu_text::Translate;

namespace options_rows {

namespace {

enum class PageId { First, Video, General };
PageId g_page = PageId::First;
size_t g_selected = 0;

struct Entry {
    Row row;
    std::function<void(int step)> step;
    std::function<Then()> pick;
};

struct LanguageName {
    uint32_t console;
    const char16_t* name;  // in the language itself
};
const LanguageName kLanguages[] = {{language::English, u"English"},
                                   {language::Spanish, u"Español"},
                                   {language::French, u"Français"},
                                   {language::German, u"Deutsch"},
                                   {language::Italian, u"Italiano"}};

int LanguageIndex() {
    auto at = std::find_if(std::begin(kLanguages), std::end(kLanguages),
                           [](const LanguageName& l) { return l.console == language::g_console; });
    return at == std::end(kLanguages) ? 0 : int(at - std::begin(kLanguages));
}

Entry LanguageEntry() {
    std::u16string text = Translate("LANGUAGE") + u": " + kLanguages[LanguageIndex()].name;
    if (kLanguages[LanguageIndex()].console != language::Get()) text += u" (" + Translate("RESTART") + u")";
    return {{text, false},
            [](int step) {
                language::g_console =
                    kLanguages[app::panel::Wrap(LanguageIndex(), step, int(std::size(kLanguages)))].console;
                app::Save();
            },
            nullptr};
}

Entry SteeringEntry() {
    std::u16string value = Translate(keyboard::GradualSteering() ? "GRADUAL" : "IMMEDIATE");
    return {{Translate("KEY STEERING") + u": " + value, false},
            [](int) {
                keyboard::SetGradualSteering(!keyboard::GradualSteering());
                app::Save();
            },
            nullptr};
}

Entry PageEntry(const char* title, PageId page) {
    return {{Translate(title), true}, nullptr, [page] {
                g_page = page;
                g_selected = 0;
                return Then::NewPage;
            }};
}

// rows of the F10 panel, by their labels there
void AddPanelRows(std::vector<Entry>& out, std::initializer_list<const char*> labels) {
    std::vector<app::panel::MenuRow> all = app::panel::SettingsRows();
    for (const char* label : labels) {
        auto row = std::find_if(all.begin(), all.end(), [&](const auto& r) { return r.label == label; });
        if (row == all.end()) continue;
        // "1: 1920x1080 (PRIMARY)", "100% (1280x768)": the list has no room for what the panel adds in brackets
        std::u16string value = Translate(row->value.substr(0, row->value.find(" (")));
        out.push_back({{Translate(label) + u": " + value, false},
                       [label = row->label](int step) { app::panel::StepSettingsRow(label, step); },
                       nullptr});
    }
}

std::vector<Entry> Entries() {
    std::vector<Entry> out;
    switch (g_page) {
        case PageId::First:
            out.push_back(PageEntry("VIDEO SETTINGS", PageId::Video));
            out.push_back({{Translate("CONTROLS"), true}, nullptr, [] {
                               g_selected = 1;  // where the player comes back to
                               return Then::Controls;
                           }});
            out.push_back(PageEntry("GENERAL", PageId::General));
            break;
        case PageId::Video:
            AddPanelRows(out, {"MONITOR", "DISPLAY MODE", "RESOLUTION", "RENDER RESOLUTION", "VERTICAL SYNC",
                               "MAX FRAME RATE", "RENDERER", "MSAA", "ANISOTROPIC FILTERING", "TEXTURE REPLACEMENT",
                               "HDR OUTPUT", "COLOUR BLIND MODE"});
            break;
        case PageId::General:
            AddPanelRows(out, {"AUDIO MODE", "PAUSE ON FOCUS LOSS"});
            out.push_back(SteeringEntry());
            out.push_back(LanguageEntry());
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
        case PageId::General:
            return Translate("GENERAL");
        default:
            return Translate("PC OPTIONS");
    }
}

std::vector<Row> Rows() {
    std::vector<Row> out;
    for (const Entry& e : Entries()) out.push_back(e.row);
    return out;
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
    if (g_page == PageId::First) return false;
    g_selected = g_page == PageId::Video ? 0 : 2;
    g_page = PageId::First;
    return true;
}

size_t Selected() { return g_selected; }

}  // namespace options_rows
