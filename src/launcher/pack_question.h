#pragma once
#include <filesystem>
#include <vector>

// The window over the pages that asks what to do with folders of textures: to use them where they are, or to copy them.
namespace launcher::pack_question {

void Ask(std::vector<std::filesystem::path> folders);
bool Open();
void Dialog();  // a window of its own, after the page's

}  // namespace launcher::pack_question
