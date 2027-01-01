#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/internal/ffx_interface.h"

namespace fsr3_shaders {

using Code = std::span<const unsigned char>;

// one kind of what a shader reads or writes, as AMD's code takes it
struct Bindings {
    std::vector<std::string> names;
    std::vector<const char*> pointers;
    std::vector<uint32_t> slots, counts, spaces;

    void Add(std::string name, uint32_t slot, uint32_t count, uint32_t space) {
        names.push_back(std::move(name));
        slots.push_back(slot);
        counts.push_back(count);
        spaces.push_back(space);
    }
};

// a compiled shader, with the places of what it reads and writes as it tells them itself. Kept to the end: pipelines
// are made from it
struct Blob {
    Bindings constants, textures, written_textures, buffers, written_buffers, samplers;
    FfxShaderBlob told{};
};

// fills in the bindings: DXIL's in reflect_dx12.cpp, SPIR-V's in reflect_vk.cpp
bool Reflect(Code code, Blob& blob);

}  // namespace fsr3_shaders
