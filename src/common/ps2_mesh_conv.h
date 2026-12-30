#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>

// PS2 Midnight Club 3 (.mesh.pck, VIF/VU1) -> Xbox (.mesh.xbck, D3D8 vertex/index buffer) automatic converter.
namespace ps2_mesh_conv {

struct Report {
    uint32_t converted = 0;
    uint32_t cached = 0;
    uint32_t failed = 0;
};

// Converts a single PS2 modStatic .mesh.pck buffer to a native Xbox .mesh.xbck buffer.
bool ConvertMeshPckToXbck(const std::vector<uint8_t>& ps2_data, std::vector<uint8_t>& xbox_out);

// Converts a mod's *.mesh.pck files into `to`, laid out as on the disc, but for those already there and up to date.
Report ConvertModFolder(const std::filesystem::path& mod_root, const std::filesystem::path& to);

}  // namespace ps2_mesh_conv
