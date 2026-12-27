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
    std::filesystem::path cache_root;  // <mod_root>/.xbox_cache when any .xbck was produced
};

// Converts a single PS2 modStatic .mesh.pck buffer to a native Xbox .mesh.xbck buffer.
bool ConvertMeshPckToXbck(const std::vector<uint8_t>& ps2_data, std::vector<uint8_t>& xbox_out);

// Scans a mod folder for *.mesh.pck files, converts any missing or outdated ones into <mod_root>/.xbox_cache/,
// and returns the cache root ready to mount in kernel::SetModOverlays().
Report ConvertModFolder(const std::filesystem::path& mod_root);

}  // namespace ps2_mesh_conv
