// The window's surface for Vulkan, on X11 or Wayland as SDL found
#include <windows.h>

#include <SDL3/SDL_vulkan.h>

#include "core/log.h"
#include "linux/vulkan_window.h"

std::vector<const char*> WindowExtensions() {
    uint32_t count = 0;
    const char* const* names = SDL_Vulkan_GetInstanceExtensions(&count);
    if (!names) LOGE("vulkan: no extensions for a window: %s", SDL_GetError());
    return names ? std::vector<const char*>(names, names + count) : std::vector<const char*>{};
}

bool WindowSurface(VkInstance instance, void* window, VkSurfaceKHR* surface) {
    if (SDL_Vulkan_CreateSurface(static_cast<SDL_Window*>(SdlWindow(static_cast<HWND>(window))), instance, nullptr, surface)) return true;
    LOGE("vulkan: %s", SDL_GetError());
    return false;
}
