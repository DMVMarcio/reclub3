#pragma once
#include <imgui.h>

#include <string_view>

// The game's own menu fonts, read from its archives, for what the port draws over the picture.
namespace game_font {

enum class Face {
    Menu,   // fonts/smallspace: the lists', with the controller's buttons among its signs
    Title,  // fonts/bigstencil
};

// The controller's buttons in the menu face
constexpr char16_t kButtonA = 0x2297, kButtonB = 0x2206, kButtonX = 0x20DE, kButtonY = 0x3007;
constexpr char16_t kButtonWhite = 0x255A, kButtonBlack = 0x255D, kTriggerLeft = 0x2514, kTriggerRight = 0x2518;

// Into ImGui's texture, which the renderer takes with the first frame
void Load();

// scale 1 is the font's own size, 28 pixels a line
float Width(Face face, std::u16string_view text, float scale);
// from the left end of its base line. The buttons keep their own colours, only color's alpha counts
void Draw(ImDrawList* list, Face face, ImVec2 at, float scale, ImU32 color, std::u16string_view text);

bool IsButton(char16_t sign);  // of the controller

// one sign, by the middle of its box
void DrawCentered(ImDrawList* list, Face face, ImVec2 middle, float scale, ImU32 color, char16_t sign);

}  // namespace game_font
