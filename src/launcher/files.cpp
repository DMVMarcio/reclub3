#include "launcher/files.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <string>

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
    const COMDLG_FILTERSPEC zip{L"ZIP", L"*.zip"};
    if (kind == Kind::Zip) dialog->SetFileTypes(1, &zip);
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

}  // namespace launcher::files
