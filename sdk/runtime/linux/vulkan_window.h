#pragma once
#include <vulkan/vulkan.h>

#include <vector>

std::vector<const char*> WindowExtensions();  // of the instance, for a surface
float HdrHeadroom();  // how much brighter than white the game's window can be, 1 without HDR; any thread
bool WindowSurface(VkInstance instance, void* window, VkSurfaceKHR* surface);
