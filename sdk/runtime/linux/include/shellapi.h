#pragma once
#include <windows.h>

void DragAcceptFiles(HWND window, BOOL on);
UINT DragQueryFileW(HDROP drop, UINT which, wchar_t* to, UINT room);
void DragFinish(HDROP drop);
void DragAcceptFiles(HWND, BOOL);
// system.cpp
constexpr DWORD SEE_MASK_DEFAULT = 0;
void* ShellExecuteW(HWND, const wchar_t* verb, const std::filesystem::path& what, const wchar_t* arguments, const wchar_t* folder, int show);
wchar_t** CommandLineToArgvW(const wchar_t* line, int* count);
inline void* LocalFree(void* memory) {
    std::free(memory);
    return nullptr;
}
