#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ps2 {

// FNV-1a: a number by which something is known again.
struct Print {
    uint32_t value = 0x811C9DC5;
    void Add(const uint8_t* data, size_t size) {
        for (size_t i = 0; i < size; ++i) value = (value ^ data[i]) * 0x01000193;
    }
    void Add(const std::vector<uint8_t>& data) { Add(data.data(), data.size()); }
};

}  // namespace ps2
