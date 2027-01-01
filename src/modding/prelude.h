#pragma once
#include <string_view>

// The part of the scripts' interface that is written in Lua itself: vectors, objects with fields, time to wait, and the
// way from an event of the game to a mod's functions. docs/MODDING.md describes what it makes.
namespace modding::prelude {

extern const std::string_view kText;

}  // namespace modding::prelude
