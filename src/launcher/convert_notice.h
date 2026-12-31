#pragma once
#include <functional>

// The first start with a big mod of the PS2 version takes some seconds before any window is there: a small one tells
// what is going on.
namespace launcher::convert_notice {

// Does `work`, which converts mods, with the window beside it once there is enough to do for one to wait.
void During(const std::function<void()>& work);

}  // namespace launcher::convert_notice
