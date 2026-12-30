#pragma once
#include <imgui.h>

#include <string>

#include "menu/option_list.h"
#include "menu/ui.h"

// A page of options as rows, and what the one looked at does: in the launcher and in the panel of the game.
namespace option_view {

using Fit = void (*)(option_list::Option&);  // makes an option over for where it is shown

bool Any(option_list::Page page, Fit fit = nullptr);
bool Rows(option_list::Page page, ImVec2 from, ImVec2 size, Fit fit = nullptr);  // true when one was changed

// one row alone, for pages that have others beside them. The way it is stepped: 0 for none
int Row(const option_list::Option& option, ImVec2 from, float width);
constexpr float kRowHeight = 48, kRowGap = 6;

// a picture over the text, of the options that have one
struct Picture {
    bool (*has)(const std::string& option);
    void (*draw)(ImDrawList* list, const std::string& option, ImVec2 from, ImVec2 size);
};
void About(ImVec2 from, ImVec2 size, const Picture* picture = nullptr);

}  // namespace option_view
