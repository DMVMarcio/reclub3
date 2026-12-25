#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>

#include <filesystem>
#include <vector>

// The launcher's window with its Direct3D 11 device and ImGui, all of it gone when it closes: the game makes its own.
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
void DragAfterFrame();  // the player holds the title bar
void Leave();
bool Lost();  // the graphics card went away, and the picture with it

ID3D11Device* Device();
ID3D11DeviceContext* Context();
void* Handle();  // HWND
bool InFront();  // of the other windows

}  // namespace launcher::window
