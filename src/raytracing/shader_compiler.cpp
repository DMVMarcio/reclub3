#include "raytracing/shader_compiler.h"

#include <vector>

#include "common/library.h"

namespace rays {

using Microsoft::WRL::ComPtr;

namespace {

DxcCreateInstanceProc Compiler() {
    static DxcCreateInstanceProc create = [] {
        HMODULE library = library::Load(L"dxcompiler.dll");
        auto proc = library ? reinterpret_cast<void*>(GetProcAddress(library, "DxcCreateInstance")) : nullptr;
        return reinterpret_cast<DxcCreateInstanceProc>(proc);
    }();
    return create;
}

}  // namespace

bool HasCompiler() { return Compiler() != nullptr; }

ComPtr<IDxcBlob> Compile(const std::string& hlsl, const char* entry, const wchar_t* profile,
                         std::span<const wchar_t* const> more, std::string& errors) {
    ComPtr<IDxcCompiler3> compiler;
    if (!Compiler() || FAILED(Compiler()(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)))) {
        errors = "dxcompiler.dll not found";
        return nullptr;
    }
    std::wstring main(entry, entry + std::char_traits<char>::length(entry));
    // HLSL 2018 reads vectors in && and ?: as the compiler of the other passes does
    std::vector<const wchar_t*> args = {L"-T", profile, L"-E", main.c_str(), L"-HV", L"2018"};
    args.insert(args.end(), more.begin(), more.end());
    DxcBuffer source{hlsl.data(), hlsl.size(), DXC_CP_UTF8};
    ComPtr<IDxcResult> result;
    HRESULT status = E_FAIL;
    if (SUCCEEDED(compiler->Compile(&source, args.data(), UINT32(args.size()), nullptr, IID_PPV_ARGS(&result))) &&
        result)
        result->GetStatus(&status);
    ComPtr<IDxcBlob> object;
    if (SUCCEEDED(status)) result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    if (!object) {
        ComPtr<IDxcBlobUtf8> text;
        if (result) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&text), nullptr);
        errors = text && text->GetStringLength() ? text->GetStringPointer() : "no compiler output";
    }
    return object;
}

}  // namespace rays
