#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <filesystem>

// The files beside the executable
namespace library {

inline std::filesystem::path Folder() {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return std::filesystem::path(exe).parent_path();
}

// a library beside the executable, by its whole path: never one of that name from elsewhere
inline HMODULE Load(const wchar_t* name) {
    return LoadLibraryExW((Folder() / name).c_str(), nullptr,
                          LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
}

}  // namespace library
