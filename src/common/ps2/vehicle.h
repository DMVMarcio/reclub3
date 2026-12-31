#pragma once
#include <cstdint>
#include <vector>

// A whole vehicle of the PS2 version: <name>.pck, and _g and _o beside it, to the Xbox's .xbck.
namespace ps2 {

std::vector<uint8_t> ConvertVehicle(const std::vector<uint8_t>& file);  // throws Broken

}  // namespace ps2
