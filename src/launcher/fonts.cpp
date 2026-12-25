#include "launcher/fonts.h"

// MC3_FONTS, the folder, comes from CMakeLists.txt. The assembler reads the files as they are
#define FONT(name, file)                                                                                  \
    __asm__(".section .rdata,\"dr\"\n.balign 16\n.globl " #name "\n" #name ":\n.incbin \"" MC3_FONTS file \
            "\"\n"                                                                                        \
            ".globl " #name "_end\n" #name "_end:\n.byte 0\n.text\n");                                    \
    extern "C" const unsigned char name[], name##_end[]

FONT(launcher_font_medium, "Barlow-Medium.ttf");
FONT(launcher_font_semibold, "Barlow-SemiBold.ttf");
FONT(launcher_font_condensed, "BarlowCondensed-BoldItalic.ttf");

namespace launcher::fonts {

std::span<const unsigned char> Medium() { return {launcher_font_medium, launcher_font_medium_end}; }
std::span<const unsigned char> SemiBold() { return {launcher_font_semibold, launcher_font_semibold_end}; }
std::span<const unsigned char> CondensedBoldItalic() { return {launcher_font_condensed, launcher_font_condensed_end}; }

}  // namespace launcher::fonts
