#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// after windows.h, which leaves them out when it is lean
#include <objidl.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include <span>
#include <string>

// DXC, the compiler of the shaders that follow rays: dxcompiler.dll beside the executable
namespace rays {

bool HasCompiler();
// shader model 6.5, with `more` arguments; null with the reason in errors. Any thread
Microsoft::WRL::ComPtr<IDxcBlob> Compile(const std::string& hlsl, const char* entry, const wchar_t* profile,
                                         std::span<const wchar_t* const> more, std::string& errors);

}  // namespace rays
