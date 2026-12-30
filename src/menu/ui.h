#pragma once
#include <imgui.h>

#include <cstdint>
#include <string>
#include <vector>

// What the launcher's pages and the panel in the game are drawn with. Places and sizes are pixels; S() makes them of
// the layout's units.
namespace ui {

enum Face { kSmall, kBody, kStrong, kTab, kHeading, kHero, kFaces };

// the game's menus: orange for what the player is on, dark red bars
constexpr ImVec4 kAmber{0.98f, 0.64f, 0.13f, 1}, kRed{0.82f, 0.11f, 0.09f, 1}, kGreen{0.42f, 0.86f, 0.47f, 1};
constexpr ImVec4 kText{0.95f, 0.95f, 0.94f, 1}, kDim{0.95f, 0.95f, 0.94f, 0.62f}, kFaint{0.95f, 0.95f, 0.94f, 0.34f};
constexpr ImVec4 kPanel{0.030f, 0.030f, 0.034f, 0.82f}, kPanelHover{0.125f, 0.115f, 0.115f, 0.90f};
constexpr ImVec4 kLine{1, 1, 1, 0.09f};

void SetScale(float pixels);         // of a unit
void LoadFonts(int faces = kFaces);  // the first ones, into ImGui's, for the scale there is
float S(float units);
ImVec2 S(float x, float y);
ImVec2 operator+(ImVec2 a, ImVec2 b);
ImU32 Paint(ImVec4 color, float alpha = 1);  // with the page's own alpha, while it fades
ImVec4 Mix(ImVec4 a, ImVec4 b, float t);

// goes from where it is to the target over some frames, remembered by its id; starts at the target
float Ease(const char* id, float target, float speed = 14);
float Ease(ImGuiID id, float target, float speed = 14);

std::string Bytes(uint64_t bytes);  // 350 MB, 11.8 GB
ImVec2 Measure(Face face, const std::string& text, float wrap = 0);
void Write(ImDrawList* list, Face face, ImVec2 at, ImU32 color, const std::string& text, float wrap = 0);
void WriteSized(ImDrawList* list, ImVec2 middle, float pixels, ImU32 color, const std::string& text);  // slanted
void WriteMiddle(ImDrawList* list, Face face, ImVec2 middle, ImU32 color, const std::string& text);
// at's y is the middle of the line; made smaller when wider than room
void WriteLine(ImDrawList* list, Face face, ImVec2 at, ImU32 color, const std::string& text, float room = 1e9f);

// a text in lines around a middle, at its top
void WriteWrapped(ImDrawList* list, Face face, ImVec2 top, ImU32 color, const std::string& text, float room);
// the squares of the game's title bars, thinning out to the left, or upwards
void Mosaic(ImDrawList* list, ImVec2 from, ImVec2 size, ImVec4 color, float alpha, bool up = false);
constexpr float kHeadingHeight = 46;
void Heading(ImDrawList* list, ImVec2 from, float width, const std::string& text);  // such a bar, over a panel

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
// a line to type in; true on Enter
bool TextField(const char* id, ImVec2 from, ImVec2 size, char* text, size_t room, ImGuiInputTextFlags flags = 0);
void Toggle(ImDrawList* list, ImGuiID id, ImVec2 right_middle, bool on, float lit);
void Progress(ImDrawList* list, ImVec2 from, ImVec2 size, float part);
void Slider(ImDrawList* list, ImVec2 from, float width, float part, float lit);  // from: its left end's middle
void Check(ImDrawList* list, ImVec2 middle, float size, ImU32 color);
void Arrow(ImDrawList* list, ImVec2 middle, float size, ImU32 color);  // a negative size points left
void Panel(ImDrawList* list, ImVec2 from, ImVec2 size);
// a row of names to choose one from, a pill around it; the one chosen
constexpr float kPillsHeight = 46;
int Pills(ImVec2 from, const std::vector<std::string>& names, int at);
// in a window of its own, with this much out of its sight: the wheel moves it smoothly
void Scroll(float most);
void ScrollBar(ImVec2 from, ImVec2 size, float whole);  // for that window, which shows a part of whole
// a rev counter that shows how much a profile asks of the computer, 0 to 1
void Dial(ImDrawList* list, ImGuiID id, ImVec2 middle, float radius, float level, float lit);

}  // namespace ui
