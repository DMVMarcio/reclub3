#pragma once
#include <imgui.h>

#include <string>

// The race's display as its options have it, drawn beside them. A change passes over the picture from the left, so that
// both can be compared.
namespace launcher::hud_preview {

bool Has(const std::string& option);  // by its label in menu/option_list.h
void Draw(ImDrawList* list, const std::string& option, ImVec2 from, ImVec2 size);
void Stop();

}  // namespace launcher::hud_preview
