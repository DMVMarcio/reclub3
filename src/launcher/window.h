#pragma once
#include <filesystem>
#include <vector>

// The launcher's window with ImGui and what it is drawn with (canvas.h), all of it gone when it closes: the game makes its own.
namespace launcher::window {

constexpr float kWidth = 1180, kHeight = 720;  // the layout's units; filling a screen there may be more of either

// frame draws one between Begin and End; fonts makes the letters again, at another scale
bool Open(void (*frame)(), void (*fonts)());
void Close();
bool Pump();  // the messages waiting; false once the player has closed it

// ImGui's new frame, on a black picture that can be drawn on at once; false while there is none
bool Begin();
void End();
float Scale();      // pixels in a unit of the layout, 1 at 96 dpi
bool StartAsked();  // by a test run

std::vector<std::filesystem::path> Dropped();  // files the player let go of over it since the last call

void Minimize();
bool Full();  // it fills the monitor
void Fill(bool on);
void OverTitle(bool is);  // the pointer: what Linux has to know before the title bar is held
void DragAfterFrame();    // the player holds it
void Leave();
bool Lost();  // the graphics card went away, and the picture with it

void* Handle();  // HWND
bool InFront();  // of the other windows

}  // namespace launcher::window
