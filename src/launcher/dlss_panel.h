#pragma once
#include <imgui.h>

// What the launcher shows of DLSS: the offer to download it, how far that is, and the terms before it.
namespace launcher::dlss_panel {

bool Offered();  // the card runs it, and its library is not here yet
bool Busy();
void Ask();   // opens the terms
void Tell();  // opens them by itself, once ever, when it is offered

void Card(ImVec2 from, ImVec2 size);                    // the offer, the progress, or that it is there
void Line(ImDrawList* list, ImVec2 from, float width);  // the progress in one line, on any page

bool Open();    // the terms are over the page
void Dialog();  // a window of its own, after the page's

}  // namespace launcher::dlss_panel
