#include "raytracing/shader_compiler.h"

#include <cwchar>
#include <vector>

#include "common/library.h"
#include "gpu/shader_store.h"
#include "gpu/shaders.h"

namespace rays {

using Microsoft::WRL::ComPtr;

namespace {

constexpr char kKeptAs[] = "rays 1";  // in the store of compiled shaders: a new one when the arguments below change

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
    uint64_t source_key = gpu::Hash(hlsl.data(), hlsl.size());
    source_key = gpu::Hash(entry, std::char_traits<char>::length(entry), source_key);
    source_key = gpu::Hash(profile, std::wcslen(profile) * sizeof(wchar_t), source_key);
    for (const wchar_t* arg : more) source_key = gpu::Hash(arg, std::wcslen(arg) * sizeof(wchar_t), source_key);
    const uint64_t key = gpu::shader_store::Key(source_key, kKeptAs);
    if (const auto kept = gpu::shader_store::Find(key); !kept.empty()) {
        ComPtr<IDxcUtils> utils;
        ComPtr<IDxcBlobEncoding> code;
        if (Compiler() && SUCCEEDED(Compiler()(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) &&
            SUCCEEDED(utils->CreateBlob(kept.data(), UINT32(kept.size()), 0, &code)))
            return code;
    }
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
        return nullptr;
    }
    gpu::shader_store::Keep(key, {static_cast<const uint8_t*>(object->GetBufferPointer()), object->GetBufferSize()},
                            true);
    return object;
}

}  // namespace rays
