#pragma once
// The build's processes (app/game_code.cpp), all in one group that ends with it
#include <windows.h>

#include <string>
#include <vector>

HANDLE StartProcess(const std::wstring& command, const std::filesystem::path& folder, int output, int& group);
void EndGroup(int group);
DWORD WaitForMultipleObjects(DWORD count, const HANDLE* processes, BOOL all, DWORD ms);  // of StartProcess alone
BOOL GetExitCodeProcess(HANDLE process, DWORD* code);
