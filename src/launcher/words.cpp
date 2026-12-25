#include "launcher/words.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string_view>

#include "common/language.h"
#include "common/utf8.h"
#include "menu/menu_text.h"

namespace launcher::words {

namespace {

// the order of every row below
constexpr uint32_t kOrder[] = {language::English, language::Spanish, language::French,
                               language::German,  language::Italian, language::Portuguese};
constexpr size_t kLanguages = std::size(kOrder);

struct Row {
    Word word;
    const char* text[kLanguages];
};
constexpr Row kWords[] = {
#include "launcher/words.inc"
};
static_assert(std::size(kWords) == CountWords);

struct HelpRow {
    const char* label;
    int cost;
    const char* text[kLanguages];
};
constexpr HelpRow kHelp[] = {
#include "launcher/help.inc"
};

size_t At() {
    for (size_t i = 0; i < kLanguages; i++)
        if (kOrder[i] == language::g_setting) return i;
    return 0;
}

}  // namespace

const char* Get(Word word) { return kWords[word].text[At()]; }

std::string With(Word word, const std::string& part) {
    std::string text = Get(word);
    if (const size_t at = text.find('#'); at != text.npos) text.replace(at, 1, part);
    return text;
}

std::string Translate(const std::string& text) { return utf8::From(menu_text::Translate(text)); }

Help About(const std::string& label) {
    for (const HelpRow& h : kHelp)
        if (label == h.label) return {h.cost, h.text[At()]};
    return {-1, ""};
}

uint32_t WindowsLanguage() {
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
        case LANG_SPANISH:
            return language::Spanish;
        case LANG_FRENCH:
            return language::French;
        case LANG_GERMAN:
            return language::German;
        case LANG_ITALIAN:
            return language::Italian;
        case LANG_PORTUGUESE:
            return language::Portuguese;
        default:
            return language::English;
    }
}

}  // namespace launcher::words
