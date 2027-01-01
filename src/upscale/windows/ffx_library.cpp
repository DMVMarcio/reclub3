#include "upscale/windows/ffx_library.h"

#ifdef MC3_FSR3

namespace ffx_library {

const ffxFunctions* Get() {
    static const ffxFunctions* const found = [] {
        static ffxFunctions all{};
        HMODULE module = library::Load(L"amd_fidelityfx_dx12.dll");
        if (module) ffxLoadFunctions(&all, module);
        const bool whole =
            module && all.CreateContext && all.DestroyContext && all.Configure && all.Query && all.Dispatch;
        return whole ? &all : nullptr;
    }();
    return found;
}

bool Offers(ID3D12Device* device, uint64_t create_type) {
    if (!device || !Get()) return false;
    uint64_t versions = 0;
    ffxQueryDescGetVersions q{};
    q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    q.createDescType = create_type;
    q.device = device;
    q.outputCount = &versions;
    return Get()->Query(nullptr, &q.header) == FFX_API_RETURN_OK && versions;
}

}  // namespace ffx_library

#endif
