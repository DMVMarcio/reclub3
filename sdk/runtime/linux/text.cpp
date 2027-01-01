// Text of <windows.h>: UTF-8 and wide characters, which hold a whole code point here, and the player's language
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string>

namespace {

// code page 850, from 0x80
constexpr wchar_t kDos[] = L"ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜø£Ø×ƒáíóúñÑªº¿®¬½¼¡«»░▒▓│┤ÁÂÀ©╣║╗╝¢¥┐└┴┬├─┼ãÃ╚╔╩╦╠═╬¤ðÐÊËÈıÍÎÏ┘┌█▄¦Ì▀ÓßÔÒõÕµþÞÚÛÙýÝ¯´\u00AD±‗¾¶§÷¸°¨·¹³²■\u00A0";
static_assert(std::size(kDos) == 129);

bool IsUtf8(const char* from, size_t n) {
    for (size_t i = 0; i < n;) {
        uint8_t c = uint8_t(from[i++]);
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : 0;
        if (c >= 0x80 && !more) return false;
        for (; more; more--, i++)
            if (i >= n || (uint8_t(from[i]) & 0xC0) != 0x80) return false;
    }
    return true;
}

}  // namespace

int MultiByteToWideChar(UINT page, DWORD, const char* from, int size, wchar_t* to, int room) {
    size_t n = size < 0 ? std::strlen(from) + 1 : size_t(size);
    if (page == CP_OEMCP && !IsUtf8(from, n)) {
        for (size_t i = 0; to && i < n && i < size_t(room); i++) to[i] = uint8_t(from[i]) < 0x80 ? wchar_t(from[i]) : kDos[uint8_t(from[i]) - 0x80];
        return int(n);
    }
    int count = 0;
    for (size_t i = 0; i < n;) {
        uint8_t c = uint8_t(from[i++]);
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        uint32_t code = more == 3 ? c & 7 : more == 2 ? c & 15 : more == 1 ? c & 31 : c < 0x80 ? c : 0xFFFD;
        for (; more; more--) {
            if (i >= n || (uint8_t(from[i]) & 0xC0) != 0x80) {
                code = 0xFFFD;
                break;
            }
            code = code << 6 | (uint8_t(from[i++]) & 0x3F);
        }
        if (to && count < room) to[count] = wchar_t(code);
        count++;
    }
    return to && room ? (count <= room ? count : 0) : count;
}

int WideCharToMultiByte(UINT, DWORD, const wchar_t* from, int size, char* to, int room, const char*, BOOL*) {
    size_t n = size < 0 ? std::wcslen(from) + 1 : size_t(size);
    std::string out;
    for (size_t i = 0; i < n; i++) {
        uint32_t c = uint32_t(from[i]);
        // halves of a pair, in text that came from the game's own 16 bit letters
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && uint32_t(from[i + 1]) >= 0xDC00 && uint32_t(from[i + 1]) < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (uint32_t(from[++i]) - 0xDC00);
        if (c < 0x80) {
            out += char(c);
        } else if (c < 0x800) {
            out += {char(0xC0 | c >> 6), char(0x80 | (c & 63))};
        } else if (c < 0x10000) {
            out += {char(0xE0 | c >> 12), char(0x80 | (c >> 6 & 63)), char(0x80 | (c & 63))};
        } else {
            out += {char(0xF0 | c >> 18), char(0x80 | (c >> 12 & 63)), char(0x80 | (c >> 6 & 63)), char(0x80 | (c & 63))};
        }
    }
    if (!to || !room) return int(out.size());
    if (out.size() > size_t(room)) return 0;
    std::memcpy(to, out.data(), out.size());
    return int(out.size());
}

// Letters apart from their accents, in Latin-1 and what the game's languages use past it
int FoldStringW(DWORD how, const wchar_t* from, int size, wchar_t* to, int room) {
    static constexpr wchar_t kLetters[] = L"ÀAÁAÂAÃAÄAÅAÇCÈEÉEÊEËEÌIÍIÎIÏIÑNÒOÓOÔOÕOÖOÙUÚUÛUÜUÝYàaáaâaãaäaåaçcèeéeêeëeìiíiîiïiñnòoóoôoõoöoùuúuûuüuýyÿyŸYŠSšsŽZžz";
    if (size < 0) size = int(std::wcslen(from)) + 1;
    if (how == MAP_PRECOMPOSED) {
        // a letter and the accent after it, as the letters with this accent in the order of the accents' row
        struct Accent {
            wchar_t mark;
            const wchar_t *with, *plain;
        };
        static constexpr Accent kAccents[] = {
            {0x300, L"ÀÈÌÒÙàèìòù", L"AEIOUaeiou"}, {0x301, L"ÁÉÍÓÚÝáéíóúý", L"AEIOUYaeiouy"}, {0x302, L"ÂÊÎÔÛâêîôû", L"AEIOUaeiou"},
            {0x303, L"ÃÕÑãõñ", L"AONaon"}, {0x308, L"ÄËÏÖÜäëïöüÿ", L"AEIOUaeiouy"}, {0x30A, L"Åå", L"Aa"}, {0x327, L"Çç", L"Cc"}, {0x30C, L"ŠšŽž", L"SsZz"}};
        int n = 0;
        for (int i = 0; i < size && n < room; i++) {
            bool joined = false;
            for (const Accent& a : kAccents) {
                const wchar_t* at = n && a.mark == from[i] ? std::wcschr(a.plain, to[n - 1]) : nullptr;
                if (!at || !*at) continue;
                to[n - 1] = a.with[at - a.plain];
                joined = true;
            }
            if (!joined) to[n++] = from[i];
        }
        return n;
    }
    for (int i = 0; i < size && i < room; i++) {
        to[i] = from[i];
        for (const wchar_t* p = kLetters; *p && from[i] >= 0xC0; p += 2)
            if (*p == from[i]) to[i] = p[1];
    }
    return size;
}

LANGID GetUserDefaultUILanguage() {
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* v = std::getenv(name);
        if (!v || !*v) continue;
        struct Language {
            char code[3];
            LANGID id;
        };
        for (const Language& l : {Language{"de", LANG_GERMAN}, {"es", LANG_SPANISH}, {"fr", LANG_FRENCH}, {"it", LANG_ITALIAN}, {"pt", LANG_PORTUGUESE}})
            if (!std::strncmp(v, l.code, 2)) return l.id;
        break;
    }
    return LANG_ENGLISH;
}
