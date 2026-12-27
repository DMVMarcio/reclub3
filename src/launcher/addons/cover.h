#pragma once
#include <imgui.h>

#include <filesystem>

// A picture from a file, for one place of a page: another file takes the place of the one before.
namespace launcher::cover {

struct Picture {
    ImTextureID id = {};
    float shape = 0;  // width over height, 0 for no picture
};
Picture Get(const std::filesystem::path& file);
Picture Logo();  // embedded ReClub 3 brand logo
void Forget();

}  // namespace launcher::cover
