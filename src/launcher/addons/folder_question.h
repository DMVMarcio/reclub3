#pragma once
#include <filesystem>

// The window over the pages that asks what to do with folders of add-ons: to use them where they are, or to copy them.
namespace launcher::folder_question {

enum class Kind { Textures, Music };
void Ask(Kind kind, std::filesystem::path folder);
bool Open();
void Dialog();  // a window of its own, after the page's

}  // namespace launcher::folder_question
