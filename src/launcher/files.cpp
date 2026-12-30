#include "launcher/files.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "common/paths.h"
#include "launcher/window.h"

using Microsoft::WRL::ComPtr;

namespace launcher::files {

std::vector<std::filesystem::path> Choose(Kind kind) {
    std::vector<std::filesystem::path> out;
    ComPtr<IFileOpenDialog> dialog;
    ComPtr<IShellItemArray> items;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return out;
    DWORD options = 0;
    dialog->GetOptions(&options);
    options |= FOS_FORCEFILESYSTEM | FOS_ALLOWMULTISELECT | (kind == Kind::Folder ? FOS_PICKFOLDERS : 0);
    dialog->SetOptions(options);
    const COMDLG_FILTERSPEC zip{L"ZIP", L"*.zip"}, music{L"MP3, OGG, WAV, FLAC", L"*.mp3;*.ogg;*.wav;*.flac"};
    if (kind != Kind::Folder) dialog->SetFileTypes(1, kind == Kind::Zip ? &zip : &music);
    if (FAILED(dialog->Show(static_cast<HWND>(window::Handle()))) || FAILED(dialog->GetResults(&items))) return out;
    DWORD count = 0;
    items->GetCount(&count);
    for (DWORD i = 0; i < count; i++) {
        ComPtr<IShellItem> item;
        PWSTR path = nullptr;
        if (FAILED(items->GetItemAt(i, &item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) continue;
        out.emplace_back(path);
        CoTaskMemFree(path);
    }
    return out;
}

std::filesystem::path SaveZip(const std::wstring& default_name) {
    ComPtr<IFileSaveDialog> dialog;
    ComPtr<IShellItem> item;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT);
    const COMDLG_FILTERSPEC zip{L"ZIP", L"*.zip"};
    dialog->SetFileTypes(1, &zip);
    dialog->SetDefaultExtension(L"zip");
    if (!default_name.empty()) dialog->SetFileName(default_name.c_str());
    if (FAILED(dialog->Show(static_cast<HWND>(window::Handle()))) || FAILED(dialog->GetResult(&item))) return {};
    PWSTR path = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return {};
    std::filesystem::path out(path);
    CoTaskMemFree(path);
    return out;
}

void Show(const std::filesystem::path& folder) {
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool Recycle(const std::filesystem::path& folder) {
    std::wstring from = folder.wstring() + L'\0';  // a list, ended by an empty name
    SHFILEOPSTRUCTW op{static_cast<HWND>(window::Handle()), FO_DELETE, from.c_str()};
    // asks by itself only when the folder is too large for the bin and would be gone for good
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_SILENT;
    SHFileOperationW(&op);
    std::error_code ec;
    return !std::filesystem::exists(folder, ec);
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
