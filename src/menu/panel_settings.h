#pragma once

#include <imgui.h>

// Launcher-styled in-game settings tabs rendered inside the modern F10 panel.
namespace panel_settings {

constexpr int kTabCount = 8;  // 0 = Party, 1..7 = settings pages

const char* TabName(int tab, bool pt);

// Renders a settings page (tab in 1..kTabCount-1) inside a scrollable child region.
// Returns the total number of rows on that page for controller navigation.
int DrawPage(int tab, float width, float max_height, int focus_row, float u, bool pt, ImFont* body, ImFont* strong);

// Steps/toggles the focused row on a settings page (delta = -1, +1, or 0 for toggle/next).
void HandlePadAction(int tab, int focus_row, int delta, bool confirm);

}  // namespace panel_settings
