#include "menu/fonts.h"

// MC3_FONTS, the folder, comes from CMakeLists.txt. The assembler reads the files as they are
#ifdef _WIN32
#define READ_ONLY ".section .rdata,\"dr\"\n"
#else
#define READ_ONLY ".section .rodata.fonts,\"a\",@progbits\n"
#endif
#define FONT(name, file)                                                                    \
    __asm__(READ_ONLY ".balign 16\n.globl " #name "\n" #name ":\n.incbin \"" MC3_FONTS file \
                      "\"\n"                                                                \
                      ".globl " #name "_end\n" #name "_end:\n.byte 0\n.text\n");            \
    extern "C" const unsigned char name[], name##_end[]

FONT(ui_font_medium, "Barlow-Medium.ttf");
FONT(ui_font_semibold, "Barlow-SemiBold.ttf");
FONT(ui_font_condensed, "BarlowCondensed-BoldItalic.ttf");

namespace fonts {

std::span<const unsigned char> Medium() { return {ui_font_medium, ui_font_medium_end}; }
std::span<const unsigned char> SemiBold() { return {ui_font_semibold, ui_font_semibold_end}; }
std::span<const unsigned char> CondensedBoldItalic() { return {ui_font_condensed, ui_font_condensed_end}; }

}  // namespace fonts
