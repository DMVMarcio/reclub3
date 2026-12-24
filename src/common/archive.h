#pragma once
#include <cstdint>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "kernel/disc.h"

// The game's "Dave" archives (.claude/knowledge/archives-and-mods.md), from the game's folder or its disc image.
class Archive {
public:
    bool Open(const std::string& file);  // "assets_x.dat". Once the kernel has the game's folder
    bool Read(const std::string& name, std::vector<uint8_t>& out);

private:
    struct Entry {
        uint32_t offset, size, stored;  // stored smaller than size: raw deflate
    };
    bool ReadAt(uint64_t at, void* out, uint32_t size);

    std::ifstream host_;
    const kernel::Disc::Entry* disc_ = nullptr;
    std::unordered_map<std::string, Entry> entries_;
};

// raw deflate (RFC 1951) into out, whose size is known; false on bad data
bool Inflate(const std::vector<uint8_t>& in, std::vector<uint8_t>& out);
