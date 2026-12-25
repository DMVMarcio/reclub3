#include "menu/button_label.h"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "input/key_names.h"
#include "input/pad_signs.h"
#include "menu/game_font.h"
#include "menu/menu_text.h"

using menu_text::Translate;

namespace button_label {

namespace {

// what fonts/smallspace.fonttex can draw of the signs and capitals a key may carry; the rest would show as nothing, and
// ¥, ¼ and ½ as the triggers of the controller
bool InFont(char16_t c) {
    constexpr std::u16string_view kBeyondAscii = u"¡°¿ÀÁÄÇÈÉÌÍÑÒÓÔÖØÙÚÜß";
    return (c > u' ' && c <= u'~' && c != u'`') || (c && kBeyondAscii.find(c) != kBeyondAscii.npos);
}

}  // namespace

std::u16string Key(const std::string& name) {
    if (name.starts_with("num")) return u"Num " + std::u16string(1, char16_t(name.back()));
    char16_t symbol = keyboard::Symbol(name);
    if (symbol == u'`') return Translate("GRAVE ACCENT");
    if (symbol == u'´') return Translate("ACUTE ACCENT");
    if (symbol >= u'à' && symbol <= u'ü') symbol = char16_t(symbol - 0x20);
    if (InFont(symbol)) return {symbol};
    std::string upper = name;
    std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return char(std::toupper(c)); });
    return Translate(upper);
}

std::u16string Controller(const std::string& name) {
    if (pad_signs::PlayStation()) {
        if (name == "a") return Translate("CROSS");
        if (name == "b") return Translate("CIRCLE");
        if (name == "x") return Translate("SQUARE");
        if (name == "y") return Translate("TRIANGLE");
        if (name == "black") return u"R1";
        if (name == "white") return u"L1";
        if (name == "left_trigger") return u"L2";
        if (name == "right_trigger") return u"R2";
        if (name == "left_thumb") return u"L3";
        if (name == "right_thumb") return u"R3";
        if (name == "start" || name == "back") {
            std::string_view word = name == "start" ? pad_signs::StartWord() : pad_signs::BackWord();
            return {word.begin(), word.end()};
        }
    }
    if (name == "a") return {game_font::kButtonA};
    if (name == "b") return {game_font::kButtonB};
    if (name == "x") return {game_font::kButtonX};
    if (name == "y") return {game_font::kButtonY};
    // today's controllers have these in place of the black and the white button
    if (name == "black") return u"RB";
    if (name == "white") return u"LB";
    if (name == "left_trigger") return u"LT";
    if (name == "right_trigger") return u"RT";
    return Translate(name);
}

}  // namespace button_label
