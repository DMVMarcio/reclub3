#pragma once
#ifndef X86_GAME_CODE  // which has no C runtime
// Included ahead of every file of the executable on Linux: names of Microsoft's C runtime that files without <windows.h>
// use, over those of the C library
#include <strings.h>
#include <sys/file.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cwchar>
#include <filesystem>
#include <string>

inline int _fseeki64(FILE* f, int64_t at, int from) { return fseeko(f, at, from); }
inline int64_t _ftelli64(FILE* f) { return ftello(f); }
inline FILE* _wfopen(const std::filesystem::path& path, const wchar_t* mode) {
    std::string plain;
    for (; *mode && *mode != L','; mode++) plain += char(*mode);
    return std::fopen(path.c_str(), plain.c_str());
}
// _SH_DENYWR: one program at a time writes it
enum { _SH_DENYWR = 0x20, _SH_DENYNO = 0x40 };
inline FILE* _wfsopen(const std::filesystem::path& path, const wchar_t* mode, int share) {
    FILE* f = _wfopen(path, mode);
    if (!f || share != _SH_DENYWR || flock(fileno(f), LOCK_EX | LOCK_NB) == 0) return f;
    std::fclose(f);
    return nullptr;
}
// kept until the program ends, as few are ever asked for
inline const wchar_t* _wgetenv(const wchar_t* name) {
    std::string plain;
    for (; *name; name++) plain += char(*name);
    const char* value = std::getenv(plain.c_str());
    return value ? (new std::wstring(std::filesystem::path(value).wstring()))->c_str() : nullptr;
}
inline int _wtoi(const wchar_t* text) { return int(std::wcstol(text, nullptr, 10)); }
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _wcsnicmp(const wchar_t* a, const wchar_t* b, size_t n) { return wcsncasecmp(a, b, n); }
inline int _wcsicmp(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
// of paths, whose characters are bytes
inline int _wcsicmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _wcsicmp(const char* a, const wchar_t* b) { return wcscasecmp(std::filesystem::path(a).wstring().c_str(), b); }
inline int localtime_s(std::tm* out, const std::time_t* time) { return localtime_r(time, out) ? 0 : 1; }
inline int gmtime_s(std::tm* out, const std::time_t* time) { return gmtime_r(time, out) ? 0 : 1; }
#endif
