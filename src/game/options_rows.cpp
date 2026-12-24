// The pages of the port's Options screen: rows of the F10 panel, the language and the keyboard
#include "game/options_rows.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <string_view>

#include "app/app.h"
#include "app/panel.h"
#include "common/key_names.h"
#include "common/keyboard.h"
#include "common/language.h"
#include "game/options_text.h"

using options_text::Translate;

namespace {

struct Entry {
    options_rows::Row row;
    std::function<void(int step)> change;
};

struct Page {
    const char* name;
    int number;                      // of the pages that share the name, 0 for one alone
    std::vector<const char*> panel;  // labels of the F10 panel
    std::vector<const char*> keys;   // controls of the keyboard
    bool language;
    bool key_defaults;
};
const Page kPages[] = {
    {"DISPLAY",
     0,
     {"MONITOR", "DISPLAY MODE", "RESOLUTION", "RENDER RESOLUTION", "VERTICAL SYNC", "MAX FRAME RATE"},
     {},
     false,
     false},
    {"GRAPHICS",
     0,
     {"RENDERER", "MSAA", "ANISOTROPIC FILTERING", "TEXTURE REPLACEMENT", "HDR OUTPUT", "COLOUR BLIND MODE"},
     {},
     false,
     false},
    {"GENERAL", 0, {"AUDIO MODE", "PAUSE ON FOCUS LOSS"}, {}, true, false},
    {"KEYBOARD",
     1,
     {},
     {"right_trigger", "left_trigger", "left_stick_left", "left_stick_right", "left_stick_up", "left_stick_down"},
     false,
     true},
    {"KEYBOARD", 2, {}, {"a", "b", "x", "y", "black", "white"}, false, false},
    {"KEYBOARD", 3, {}, {"start", "back", "dpad_up", "dpad_down", "dpad_left", "dpad_right"}, false, false},
    {"KEYBOARD",
     4,
     {},
     {"right_stick_up", "right_stick_down", "right_stick_left", "right_stick_right", "left_thumb", "right_thumb"},
     false,
     false},
};
int g_page = 0;

struct LanguageName {
    uint32_t console;
    const char16_t* name;  // in the language itself
};
const LanguageName kLanguages[] = {{language::English, u"English"},
                                   {language::Spanish, u"Español"},
                                   {language::French, u"Français"},
                                   {language::German, u"Deutsch"},
                                   {language::Italian, u"Italiano"}};

Entry PageEntry() {
    const Page& page = kPages[g_page];
    std::u16string text = Translate("PAGE") + u": " + Translate(page.name);
    if (page.number) text += {u' ', char16_t(u'0' + page.number)};
    return {{text, false}, [](int step) { g_page = app::panel::Wrap(g_page, step, int(std::size(kPages))); }};
}

Entry PanelEntry(const app::panel::MenuRow& row) {
    // "1: 1920x1080 (PRIMARY)", "100% (1280x768)": the list has no room for what the panel adds in brackets
    std::u16string value = Translate(row.value.substr(0, row.value.find(" (")));
    return {{Translate(row.label) + u": " + value, false},
            [label = row.label](int step) { app::panel::StepSettingsRow(label, step); }};
}

int LanguageIndex() {
    auto at = std::find_if(std::begin(kLanguages), std::end(kLanguages),
                           [](const LanguageName& l) { return l.console == language::g_console; });
    return at == std::end(kLanguages) ? 0 : int(at - std::begin(kLanguages));
}

Entry LanguageEntry() {
    std::u16string text = Translate("LANGUAGE") + u": " + kLanguages[LanguageIndex()].name;
    if (kLanguages[LanguageIndex()].console != language::Get()) text += u" (" + Translate("RESTART") + u")";
    return {{text, false}, [](int step) {
                language::g_console =
                    kLanguages[app::panel::Wrap(LanguageIndex(), step, int(std::size(kLanguages)))].console;
                app::Save();
            }};
}

// what fonts/smallspace.fonttex can draw of the signs and capitals a key may carry; the rest would show as nothing
bool InFont(char16_t c) {
    constexpr std::u16string_view kBeyondAscii = u"¡¥°¼½¿ÀÁÄÇÈÉÌÍÑÒÓÔÖØÙÚÜß";
    return (c > u' ' && c <= u'~' && c != u'`') || (c && kBeyondAscii.find(c) != kBeyondAscii.npos);
}

std::u16string KeyText(const std::string& key) {
    if (key.starts_with("num")) return u"Num " + std::u16string(1, char16_t(key.back()));
    char16_t symbol = keyboard::Symbol(key);
    if (symbol == u'`') return Translate("GRAVE ACCENT");
    if (symbol == u'´') return Translate("ACUTE ACCENT");
    if (symbol >= u'à' && symbol <= u'ü') symbol = char16_t(symbol - 0x20);
    if (InFont(symbol)) return {symbol};
    std::string upper = key;
    std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return char(std::toupper(c)); });
    return Translate(upper);
}

Entry KeyEntry(const std::string& control) {
    std::u16string value;
    if (keyboard::Capturing(control)) {
        value = Translate("PRESS A KEY");
    } else {
        for (const std::string& key : keyboard::Keys(control)) value += (value.empty() ? u"" : u", ") + KeyText(key);
    }
    return {{Translate(control) + u": " + value, true}, [control](int) { keyboard::Capture(control); }};
}

Entry KeyDefaultsEntry() {
    return {{Translate("DEFAULT KEYS"), true}, [](int) {
                keyboard::RestoreDefaults();
                app::Save();
            }};
}

std::vector<Entry> Entries() {
    const Page& page = kPages[g_page];
    std::vector<Entry> out = {PageEntry()};
    std::vector<app::panel::MenuRow> all;
    if (!page.panel.empty()) all = app::panel::SettingsRows();
    for (const char* label : page.panel) {
        auto row = std::find_if(all.begin(), all.end(), [&](const auto& r) { return r.label == label; });
        if (row != all.end()) out.push_back(PanelEntry(*row));
    }
    if (page.language) out.push_back(LanguageEntry());
    for (const char* control : page.keys) out.push_back(KeyEntry(control));
    if (page.key_defaults) out.push_back(KeyDefaultsEntry());
    return out;
}

void Change(size_t row, int step) {
    std::vector<Entry> entries = Entries();
    if (row < entries.size()) entries[row].change(step);
}

}  // namespace

namespace options_rows {

std::vector<Row> Rows() {
    std::vector<Row> out;
    for (const Entry& e : Entries()) out.push_back(e.row);
    return out;
}

void Pick(size_t row) { Change(row, 0); }
void Step(size_t row, int step) { Change(row, step); }

bool Update() {
    if (!keyboard::CaptureEnded()) return false;
    app::Save();
    return true;
}

}  // namespace options_rows
