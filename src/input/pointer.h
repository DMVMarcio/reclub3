#pragma once
#include <cstdint>

// The mouse as something that points at a place in the window and clicks there, for menus. What turns the camera with it
// is look.h.
namespace pointer {

inline bool g_in_menus = true;  // the setting: the game's own menus take it

enum Button { kLeft, kRight, kButtons };

struct News {
    float x = 0, y = 0;  // where it is, 0 to 1 across and down the window
    bool moved = false;
    int clicks[kButtons]{};
    int wheel = 0;  // notches, away from the player above 0
};

News Take();  // since the last call

// While a menu takes the clicks, the mouse's buttons are no keys of the controls. To be said again each frame.
void Claim();
bool Claimed();

// Hide the cursor in the driving view, independently of camera input and menu clicks.
void SetDriving(bool driving);
void SetPanelOpen(bool open);
bool PanelOpen();

// for test runs, as if the mouse had
void MoveTo(float x, float y);
void Click(Button button);
void Turn(int notches);

void Message(void* window, uint32_t msg, uintptr_t wp, intptr_t lp);  // the window's, on its thread
bool CursorMessage(void* window, uint32_t msg, intptr_t lp);
void RefreshCursor(void* window);

}  // namespace pointer
