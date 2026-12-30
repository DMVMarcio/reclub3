#include "common/net_words.h"

#include <iterator>

#include "common/language.h"

namespace net_words {

namespace {

struct Row {
    Word word;
    const char* text[language::kColumns];
};
constexpr Row kWords[] = {
#include "common/net_words.inc"
};
static_assert(std::size(kWords) == CountWords);
static_assert([] {
    for (size_t i = 0; i < std::size(kWords); i++)
        if (kWords[i].word != Word(i)) return false;
    return true;
}());

}  // namespace

std::string Get(Word word) { return kWords[word].text[language::Column(language::Get())]; }

std::string With(Word word, std::initializer_list<std::string_view> parts) {
    std::string text = Get(word);
    size_t from = 0;
    for (std::string_view part : parts) {
        const size_t at = text.find('#', from);
        if (at == text.npos) break;
        text.replace(at, 1, part);
        from = at + part.size();
    }
    return text;
}

}  // namespace net_words
