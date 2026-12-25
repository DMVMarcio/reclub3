#pragma once
#include <span>

// The letters of the launcher and the overlay, inside the executable: Barlow by Jeremy Tribby, SIL Open Font License
// 1.1 (fonts/OFL-Barlow.txt).
namespace fonts {

std::span<const unsigned char> Medium();
std::span<const unsigned char> SemiBold();
std::span<const unsigned char> CondensedBoldItalic();

}  // namespace fonts
