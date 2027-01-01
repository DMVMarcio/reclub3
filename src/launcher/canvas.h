#pragma once
#include <imgui.h>

#include <cstdint>
#include <memory>
#include <string>

// What the launcher draws with: Direct3D 11 on Windows (windows/canvas.cpp), Vulkan on Linux (linux/canvas.cpp). ImGui's
// renderer comes and goes with it.
namespace launcher::canvas {

bool Open(void* window);  // HWND; ImGui's context is there
void Close();
void Resized();
bool Begin();          // a black picture, drawn on at once; false while there is none
void ForgetLetters();  // ImGui's are made again, before its new frame
void NewFrame();
bool End();  // with what ImGui has; false when the graphics card went away

struct Picture {
    ImTextureID id = {};
    std::shared_ptr<void> held;  // for as long as it is shown
    explicit operator bool() const { return held != nullptr; }
};
// BGRA, top row first; smaller: with what it takes to be shown much smaller
Picture Upload(const uint32_t* pixels, uint32_t width, uint32_t height, bool smaller);

// A picture computed over the whole window: HLSL with one buffer of constants, b0, and a corner for each of three
// vertices
class Pass {
public:
    virtual ~Pass() = default;
};
struct Shaders {
    std::shared_ptr<void> vertex, pixel;
    explicit operator bool() const { return vertex && pixel; }
};
Shaders Compile(const std::string& hlsl, const char* vertex, const char* pixel);  // any thread
std::unique_ptr<Pass> Make(const Shaders& shaders, size_t constants);
void Draw(Pass& pass, const void* constants, float width, float height);  // between Begin and NewFrame's drawing

}  // namespace launcher::canvas
