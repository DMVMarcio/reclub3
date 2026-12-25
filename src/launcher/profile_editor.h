#pragma once
#include <imgui.h>

#include <cstdint>
#include <string>

#include "launcher/own_profiles.h"

// The window over the pages that makes one of the player's own profiles, names it, copies it and deletes it.
namespace launcher::profile_editor {

void New();         // of the settings as they are
void Edit(int id);  // profiles::kReady and on
bool Open();
void Dialog();      // a window of its own, after the page's
bool ToGraphics();  // once: the player went on to change what the profile holds

std::string NameOf(const own_profiles::Own& own);
ImVec4 Color(uint32_t color);

}  // namespace launcher::profile_editor
