#pragma once
#include <string>
#include <string_view>

#include "menu/key_cap.h"
#include "menu/shapes.h"

// The buttons of a controller as small pictures, beside key_cap's of a key: those of the console's in the manner of the
// game's own, or those of a PlayStation's (input/pad_signs.h), sharp at any size. By the console's control.
namespace pad_button {

// Paint a part of a picture anew, whatever was there. The dark ring around a round button, by its outer edge, may be 0
void Round(key_cap::Picture& on, const std::string& control, shapes::Point middle, float radius, float ring);
struct Box {
    float left, top, right, bottom;
};
void Trigger(key_cap::Picture& on, const Box& box, std::string_view name);

key_cap::Picture Draw(const std::string& control, int size);  // alone in a square, as the game's movies have them

// a plate with a word on it, such as SHARE
key_cap::Picture Plate(const std::string& word, int w, int h);
int WidthOf(const std::string& word, int h);

}  // namespace pad_button
