#include "common/music/song_notice.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string_view>

#include "common/accents.h"
#include "common/language.h"
#include "common/music/song_tags.h"
#include "common/paths.h"

namespace song_notice {

namespace {

constexpr size_t kLine = 40;     // the longest lines of the game's own notices
constexpr size_t kStation = 28;  // what the options' row has room for

// the fonts have the letters of the game's five languages, and those of Portuguese only when it runs in it
constexpr std::u16string_view kLacking = u"ÂÃÊÔÕãôõ";

// what stands for a letter the fonts lack: the same one without its accent
char16_t Simple(char16_t c) {
    switch (c) {
        case u'\u2018':
        case u'\u2019':
            return u'\'';
        case u'\u201C':
        case u'\u201D':
        case u'"':
            return u'\'';  // the title stands between the others
        case u'\u2013':
        case u'\u2014':
            return u'-';
    }
    const bool lacking = !language::Translated() && kLacking.find(c) != kLacking.npos;
    if (c < 0x7F || (c >= 0xC0 && c <= 0xFF && !lacking)) return c;
    wchar_t apart[8] = {};
    const wchar_t whole = wchar_t(c);
    FoldStringW(MAP_COMPOSITE | MAP_FOLDCZONE, &whole, 1, apart, 7);
    return apart[0] >= 0x20 && apart[0] < 0x7F ? char16_t(apart[0]) : u'?';
}

std::u16string Fit(const std::wstring& text, size_t most) {
    // letters whose accent is a character of its own become one
    std::wstring whole(text.size() + 1, L'\0');
    const int size =
        text.empty() ? 0 : FoldStringW(MAP_PRECOMPOSED, text.data(), int(text.size()), whole.data(), int(whole.size()));
    whole.resize(size_t(size));
    std::u16string out;
    for (const wchar_t c : size ? whole : text) out += Simple(char16_t(c));
    if (out.size() > most) {
        out.resize(most - 3);
        while (!out.empty() && out.back() == u' ') out.pop_back();
        out += u"...";
    }
    return out;
}

const char16_t* By() {
    switch (language::Get()) {
        case language::Spanish:
        case language::Portuguese:
            return u"de ";
        case language::French:
            return u"par ";
        case language::German:
            return u"von ";
        case language::Italian:
            return u"di ";
        default:
            return u"by ";
    }
}

}  // namespace

std::u16string Of(const std::filesystem::path& song) {
    song_tags::Tags tags;
    song_tags::Get(song, tags);
    std::u16string out = u"\"" + Fit(tags.title, kLine) + u"\"";
    if (!tags.artist.empty()) out += u"\n" + (By() + Fit(tags.artist, kLine));
    return out;
}

std::u16string Station(const std::string& name) {
    std::u16string out = Fit(paths::From(name).wstring(), kStation);
    if (language::Translated())
        for (char16_t& c : out) c = accents::Plain(c);
    return out;
}

}  // namespace song_notice
