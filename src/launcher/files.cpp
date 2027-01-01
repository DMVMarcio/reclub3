#include "launcher/files.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "common/paths.h"

namespace launcher::files {

void Show(const std::filesystem::path& folder) {
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

std::string NameOf(const std::filesystem::path& path) {
    std::error_code ec;
    return paths::Utf8(std::filesystem::is_directory(path, ec) ? path.filename() : path.stem());
}

std::wstring Plain(const std::wstring& name) {
    const int from = int(name.size());
    std::string plain(size_t(WideCharToMultiByte(CP_ACP, 0, name.data(), from, nullptr, 0, "_", nullptr)), '\0');
    WideCharToMultiByte(CP_ACP, 0, name.data(), from, plain.data(), int(plain.size()), "_", nullptr);
    return std::filesystem::path(plain).wstring();
}

std::filesystem::path Free(const std::filesystem::path& folder, const std::wstring& wanted,
                           const std::wstring& ending) {
    std::wstring name;
    for (wchar_t c : wanted)
        name += c < 32 || std::wstring_view(L"<>:\"/\\|?*").find(c) != std::wstring_view::npos ? L'_' : c;
    name.resize(std::min<size_t>(name.size(), 80));
    while (!name.empty() && (name.back() == L'.' || name.back() == L' ')) name.pop_back();
    while (!name.empty() && (name.front() == L'.' || name.front() == L' ')) name.erase(0, 1);
    if (name.empty()) name = L"addon";
    std::error_code ec;
    std::filesystem::path path = folder / (name + ending);
    for (int i = 2; std::filesystem::exists(path, ec); i++) path = folder / (name + L" " + std::to_wstring(i) + ending);
    return path;
}

}  // namespace launcher::files
