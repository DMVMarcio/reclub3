// Compiled shaders kept between runs, for every compiler: shadercache/<exe>_shaders.bin beside the exe. Any thread.
// A port may come with those of its own passes in shaders.bin beside the exe, so that the first run does not make them
// either; XBE_KEEP_PASSES=1 writes that file. Shaders made from the title's own programs never go there.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace gpu::shader_store {

// of a source and everything its compiler was given; compiler tells one compiler and its fixed arguments from another
uint64_t Key(uint64_t source, std::string_view compiler);
std::span<const uint8_t> Find(uint64_t key);  // empty when it is not kept; stays valid
void Keep(uint64_t key, std::span<const uint8_t> code, bool pass);

}  // namespace gpu::shader_store
