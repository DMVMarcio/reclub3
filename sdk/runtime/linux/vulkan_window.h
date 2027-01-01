#pragma once
#include <vulkan/vulkan.h>

#include <vector>

std::vector<const char*> WindowExtensions();  // of the instance, for a surface
bool WindowSurface(VkInstance instance, void* window, VkSurfaceKHR* surface);
