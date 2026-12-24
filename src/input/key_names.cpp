#include "input/key_names.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace keyboard {

const std::vector<KeyName>& KeyNames() {
    static const std::vector<KeyName> names = [] {
        // Shift, Ctrl and Alt before their sides: a pressed key gets the first name that fits.
        // F3, F4 and F10 belong to the runtime
        std::vector<KeyName> out = {
            {"up", VK_UP},
            {"down", VK_DOWN},
            {"left", VK_LEFT},
            {"right", VK_RIGHT},
            {"enter", VK_RETURN},
            {"escape", VK_ESCAPE},
            {"space", VK_SPACE},
            {"tab", VK_TAB},
            {"shift", VK_SHIFT},
            {"ctrl", VK_CONTROL},
            {"alt", VK_MENU},
            {"lshift", VK_LSHIFT},
            {"rshift", VK_RSHIFT},
            {"lctrl", VK_LCONTROL},
            {"rctrl", VK_RCONTROL},
            {"insert", VK_INSERT},
            {"delete", VK_DELETE},
            {"home", VK_HOME},
            {"end", VK_END},
            {"pageup", VK_PRIOR},
            {"pagedown", VK_NEXT},
            {"backspace", VK_BACK},
            {"capslock", VK_CAPITAL},
            {"multiply", VK_MULTIPLY},
            {"add", VK_ADD},
            {"subtract", VK_SUBTRACT},
            {"decimal", VK_DECIMAL},
            {"divide", VK_DIVIDE},
            {"f1", VK_F1},
            {"f2", VK_F2},
            {"f5", VK_F5},
            {"f6", VK_F6},
            {"f7", VK_F7},
            {"f8", VK_F8},
            {"f9", VK_F9},
            {"f11", VK_F11},
            {"f12", VK_F12},
            // named after the American keyboard, elsewhere they type something else
            {"comma", VK_OEM_COMMA},
            {"period", VK_OEM_PERIOD},
            {"minus", VK_OEM_MINUS},
            {"equals", VK_OEM_PLUS},
            {"semicolon", VK_OEM_1},
            {"slash", VK_OEM_2},
            {"grave", VK_OEM_3},
            {"lbracket", VK_OEM_4},
            {"backslash", VK_OEM_5},
            {"rbracket", VK_OEM_6},
            {"quote", VK_OEM_7},
            {"oem8", VK_OEM_8},
            {"oem102", VK_OEM_102},
            {"mouse_left", VK_LBUTTON},
            {"mouse_right", VK_RBUTTON},
            {"mouse_middle", VK_MBUTTON},
            {"mouse_4", VK_XBUTTON1},
            {"mouse_5", VK_XBUTTON2},
            {"abnt1", 0xC1},
            {"abnt2", 0xC2},
        };
        for (char c = 'a'; c <= 'z'; c++) out.push_back({std::string(1, c), c - 'a' + 'A'});
        for (char c = '0'; c <= '9'; c++) {
            out.push_back({std::string(1, c), c});
            out.push_back({std::string("num") + c, VK_NUMPAD0 + (c - '0')});
        }
        return out;
    }();
    return names;
}

int KeyCode(const std::string& name) {
    for (const KeyName& k : KeyNames())
        if (name == k.name) return k.vk;
    return 0;
}

char16_t Symbol(const std::string& name) {
    int vk = KeyCode(name);
    bool punctuation =
        (vk >= VK_OEM_1 && vk <= VK_OEM_3) || (vk >= VK_OEM_4 && vk <= VK_OEM_102) || vk == 0xC1 || vk == 0xC2;
    // the low word: the high bit marks an accent that waits for its letter
    return punctuation ? char16_t(MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_CHAR)) : u'\0';
}

}  // namespace keyboard
