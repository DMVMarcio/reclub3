#pragma once
#include <span>

// The launcher's letters, inside the executable: Barlow by Jeremy Tribby, SIL Open Font License 1.1 (fonts/OFL-Barlow.txt).
namespace launcher::fonts {

std::span<const unsigned char> Medium();
std::span<const unsigned char> SemiBold();
std::span<const unsigned char> CondensedBoldItalic();

}  // namespace launcher::fonts
