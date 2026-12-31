#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// The sounds of an engine: on the PS2 a bank of its sound library (audio/banks/<name>.bnk), on the Xbox a sound bank
// and a wave bank of XACT's (audio/xbanks/<name>.xsb and .xwb). Beside both, <name>.td tells which sound is which.
namespace ps2 {

// Whether it is an engine's, by its name. The others are made of chances and steps that XACT does in another way.
bool IsEngineBank(const std::filesystem::path& file);

struct XboxBank {
    std::vector<uint8_t> sounds;  // .xsb
    std::vector<uint8_t> waves;   // .xwb
    std::string list;             // .td
};
// `list` is the PS2's .td, `name` the file's without its ending. Throws Broken.
XboxBank ConvertEngineBank(const std::vector<uint8_t>& bank, const std::string& list, const std::string& name);

}  // namespace ps2
