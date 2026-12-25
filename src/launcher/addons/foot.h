#pragma once
#include <imgui.h>

#include <cstdint>
#include <string>

// What stands under a section's list while something is installed, in the place of its buttons.
namespace launcher::foot {

constexpr float kHeight = 62;  // with the space over it

// how far it has come, in bytes; true: the player gives it up
bool Installing(ImVec2 from, float width, const std::string& name, uint64_t done, uint64_t whole);
bool Fault(ImVec2 from, float width, const std::string& text);  // true: it was read

}  // namespace launcher::foot
