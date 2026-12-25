#pragma once
#include <imgui.h>

#include <string>

// What the launcher's pages are drawn with. Places and sizes are pixels; S() makes them of the layout's units.
namespace launcher::ui {

enum Face { kSmall, kBody, kStrong, kTab, kHeading, kHero, kFaces };

constexpr ImVec4 kAmber{1.0f, 0.69f, 0.10f, 1}, kRed{0.90f, 0.16f, 0.12f, 1}, kGreen{0.42f, 0.86f, 0.47f, 1};
constexpr ImVec4 kText{0.95f, 0.95f, 0.94f, 1}, kDim{0.95f, 0.95f, 0.94f, 0.62f}, kFaint{0.95f, 0.95f, 0.94f, 0.34f};
constexpr ImVec4 kPanel{0.045f, 0.047f, 0.058f, 0.80f}, kPanelHover{0.13f, 0.13f, 0.15f, 0.86f};
constexpr ImVec4 kLine{1, 1, 1, 0.09f};

void LoadFonts();
float S(float units);
ImVec2 S(float x, float y);
ImVec2 operator+(ImVec2 a, ImVec2 b);
ImU32 Paint(ImVec4 color, float alpha = 1);  // with the page's own alpha, while it fades
ImVec4 Mix(ImVec4 a, ImVec4 b, float t);

// goes from where it is to the target over some frames, remembered by its id; starts at the target
float Ease(const char* id, float target, float speed = 14);
float Ease(ImGuiID id, float target, float speed = 14);

ImVec2 Measure(Face face, const std::string& text, float wrap = 0);
void Write(ImDrawList* list, Face face, ImVec2 at, ImU32 color, const std::string& text, float wrap = 0);
void WriteMiddle(ImDrawList* list, Face face, ImVec2 middle, ImU32 color, const std::string& text);
// at's y is the middle of the line; made smaller when wider than room
void WriteLine(ImDrawList* list, Face face, ImVec2 at, ImU32 color, const std::string& text, float room = 1e9f);

// an area that takes the pointer, the keyboard and the controller
struct Area {
    ImVec2 from, to;
    ImGuiID id = 0;
    bool over = false, held = false, focused = false, clicked = false;
    bool Lit() const { return over || focused; }
};
Area Touch(const char* id, ImVec2 from, ImVec2 size);
void FocusNext();                                             // the keyboard goes to the next one touched
void Focus(ImDrawList* list, const Area& area, float round);  // the frame around what the keyboard is on

enum class Look { Main, Plain, Quiet };
bool Button(const char* id, ImVec2 from, ImVec2 size, const std::string& text, Look look, bool enabled = true);
void Toggle(ImDrawList* list, ImGuiID id, ImVec2 right_middle, bool on, float lit);
void Progress(ImDrawList* list, ImVec2 from, ImVec2 size, float part);
void Check(ImDrawList* list, ImVec2 middle, float size, ImU32 color);
void Arrow(ImDrawList* list, ImVec2 middle, float size, ImU32 color);  // a negative size points left
// a rev counter that shows how much a profile asks of the computer, 0 to 1
void Dial(ImDrawList* list, ImGuiID id, ImVec2 middle, float radius, float level, float lit);

}  // namespace launcher::ui
