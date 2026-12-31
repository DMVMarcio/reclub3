#pragma once
#ifdef MC3_FSR3

#include "common/library.h"
// the library's own headers want the two above
#include <d3d12.h>
#include <ffx_api/dx12/ffx_api_dx12.h>
#include <ffx_api/ffx_api_loader.h>

// AMD's library beside the executable, with FSR 3's enlarging and its frames in between
namespace ffx_library {

const ffxFunctions* Get();                                // null without it
bool Offers(ID3D12Device* device, uint64_t create_type);  // whether it can make this on the graphics card

}  // namespace ffx_library

#endif
