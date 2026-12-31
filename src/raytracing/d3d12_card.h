#pragma once
struct ID3D12Device;

namespace rays {

// whether it can follow rays inside pixel shaders, and the compiler for them is there
bool Available(ID3D12Device* device);

}  // namespace rays
