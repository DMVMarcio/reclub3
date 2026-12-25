#include "menu/button_words.h"

#include <vector>

#include "common/utf8.h"
#include "input/controls.h"
#include "input/keyboard.h"
#include "input/pad_signs.h"
#include "menu/button_label.h"
#include "menu/game_font.h"

namespace button_words {

namespace {

constexpr size_t kNone = controls::kCount;

size_t OfSign(char16_t c) {
    switch (c) {
        case game_font::kButtonA:
            return controls::Index("a");
        case game_font::kButtonB:
            return controls::Index("b");
        case game_font::kButtonX:
            return controls::Index("x");
        case game_font::kButtonY:
            return controls::Index("y");
        case game_font::kButtonWhite:
            return controls::Index("white");
        case game_font::kButtonBlack:
            return controls::Index("black");
        case game_font::kTriggerLeft:
        case u'½':  // the font draws these as the triggers of the French, Spanish and Italian texts
        case u'¥':
        case u'░':
            return controls::Index("left_trigger");
        case game_font::kTriggerRight:
        case u'¼':
        case u'▒':
            return controls::Index("right_trigger");
        default:
            return kNone;
    }
}

struct Phrase {
    std::u16string_view words;
    std::vector<const char*> controls;
};
// as fonts/mcstrings_x.strtbl and portuguese.inc have them. The words in capitals are in it only as the buttons' names
const std::vector<Phrase>& Phrases() {
    static const std::vector<const char*> kPad = {"dpad_up", "dpad_down", "dpad_left", "dpad_right"};
    static const std::vector<Phrase> phrases = {
        {u"START", {"start"}},
        {u"BACK", {"back"}},
        {u"SELECT", {"back"}},
        {u"click the left thumbstick", {"left_thumb"}},
        {u"Linken Ministick klicken", {"left_thumb"}},
        {u"Clic en stick anlg. izq.", {"left_thumb"}},
        {u"App. sur le stick analogique gauche", {"left_thumb"}},
        {u"premi la levetta sinistra", {"left_thumb"}},
        {u"clique no analógico esquerdo", {"left_thumb"}},
        {u"click the right thumbstick", {"right_thumb"}},
        {u"Rechten Ministick klicken", {"right_thumb"}},
        {u"Clic en el stick anlg. der.", {"right_thumb"}},
        {u"App. sur le stick analogique droit", {"right_thumb"}},
        {u"premi la levetta destra", {"right_thumb"}},
        {u"clique no analógico direito", {"right_thumb"}},
        {u"left trigger", {"left_trigger"}},
        {u"Schalter links", {"left_trigger"}},
        {u"disparador izquierdo", {"left_trigger"}},
        {u"gâchette gauche", {"left_trigger"}},
        {u"grilletto sinistro", {"left_trigger"}},
        {u"gatilho esquerdo", {"left_trigger"}},
        {u"right trigger", {"right_trigger"}},
        {u"Schalter rechts", {"right_trigger"}},
        {u"disparador derecho", {"right_trigger"}},
        {u"Gâchette droite", {"right_trigger"}},
        {u"grilletto destro", {"right_trigger"}},
        {u"gatilho direito", {"right_trigger"}},
        {u"directional pad", kPad},
        {u"Steuerkreuz", kPad},
        {u"mando de dirección", kPad},
        {u"BMD", kPad},
        {u"Tasto direzionale", kPad},
        {u"direcional", kPad},
    };
    return phrases;
}

bool IsLetter(char16_t c) { return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c >= 0xC0; }

const Phrase* PhraseAt(std::u16string_view text, size_t at) {
    if (!IsLetter(text[at]) || (at && IsLetter(text[at - 1]))) return nullptr;
    for (const Phrase& p : Phrases()) {
        size_t end = at + p.words.size();
        if (text[at] == p.words[0] && text.substr(at).starts_with(p.words) &&
            (end == text.size() || !IsLetter(p.words.back()) || !IsLetter(text[end])))
            return &p;
    }
    return nullptr;
}

// false when no key presses it
bool AddKey(std::u16string& out, size_t control, bool brackets) {
    std::string key = keyboard::MainKey(control);
    if (key.empty()) return false;
    out += brackets ? u"[" + button_label::Key(key) + u"]" : button_label::Key(key);
    return true;
}

}  // namespace

std::u16string WithKeys(std::u16string_view text, bool brackets) {
    std::u16string out;
    size_t taken = 0;
    for (size_t i = 0; i < text.size(); i++) {
        std::u16string keys;
        size_t length = 1;
        if (const Phrase* phrase = PhraseAt(text, i)) {
            length = phrase->words.size();
            for (const char* control : phrase->controls) AddKey(keys, controls::Index(control), brackets);
        } else if (size_t control = OfSign(text[i]); control != kNone) {
            AddKey(keys, control, brackets);
        }
        if (keys.empty()) continue;
        out += text.substr(taken, i - taken);
        out += keys;
        taken = i + length;
        i = taken - 1;
    }
    if (taken) out += text.substr(taken);
    return out;
}

std::string WithKeys(std::string_view utf8, bool brackets) {
    return utf8::From(WithKeys(std::u16string_view(utf8::To16(utf8)), brackets));
}

std::u16string WithNames(std::u16string_view text) {
    std::u16string out;
    size_t taken = 0;
    for (size_t i = 0; i < text.size(); i++) {
        const Phrase* phrase = PhraseAt(text, i);
        if (!phrase) continue;
        std::string_view control = phrase->controls.front(), name = control == "start"  ? pad_signs::StartWord()
                                                                    : control == "back" ? pad_signs::BackWord()
                                                                                        : "";
        if (name.empty()) continue;
        out += text.substr(taken, i - taken);
        out.append(name.begin(), name.end());
        taken = i + phrase->words.size();
        i = taken - 1;
    }
    if (taken) out += text.substr(taken);
    return out;
}

std::string WithNames(std::string_view utf8) { return utf8::From(WithNames(std::u16string_view(utf8::To16(utf8)))); }

}  // namespace button_words
