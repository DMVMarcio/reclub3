#include "launcher/words.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <iterator>

#include "common/language.h"
#include "common/utf8.h"
#include "menu/menu_text.h"

namespace launcher::words {

namespace {

struct Row {
    Word word;
    const char* text[language::kColumns];
};
constexpr Row kWords[] = {
#include "launcher/words.inc"
};
static_assert(std::size(kWords) == CountWords);

}  // namespace

const char* Get(Word word) { return kWords[word].text[language::Column(language::g_setting)]; }

std::string With(Word word, const std::string& part) {
    std::string text = Get(word);
    if (const size_t at = text.find('#'); at != text.npos) text.replace(at, 1, part);
    return text;
}

std::string Translate(const std::string& text) { return utf8::From(menu_text::Translate(text)); }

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
