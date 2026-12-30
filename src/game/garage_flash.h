#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct X86Context;

// The lists that the garage's Flash movie (vs_vp_<car>.swf) keeps for its menus: names, status and price of each
// entry. swf is [[garage + 0x18] + 8].
namespace garage_flash {

// Variables of the movie, and the buffers in the garage object that the game shows them from
constexpr uint32_t kStaticNamesVar = 0x0045B09C;  // "Names" (cyan banner)
constexpr uint32_t kStaticDescVar = 0x0045A1D4;   // "Description" (description box)
constexpr uint32_t kNamesBuf = 0x1D;              // 200 bytes
constexpr uint32_t kDescBuf = 0xD1F;              // 250 bytes

struct FlashVal {
    uint32_t value = 0;
    uint32_t type = 7;  // undefined
};

struct ArrayBackup {
    bool valid = false;
    uint32_t swf = 0;
    std::string name;
    std::vector<FlashVal> items;
};

// -1 when there is no such list
int ArrayLength(X86Context& ctx, uint32_t swf, const char* array_name);
int AppendFlashArrayString(X86Context& ctx, uint32_t swf, const char* array_name, uint32_t value_str_va,
                           int skip_if_len_at_least = -1);
bool BackupFlashArray(X86Context& ctx, uint32_t swf, const char* array_name, ArrayBackup& bak);
void RestoreFlashArray(X86Context& ctx, uint32_t swf, ArrayBackup& bak);
void WriteFlashArrayStrings(X86Context& ctx, uint32_t swf, const char* array_name, const std::vector<uint32_t>& ptrs);

// Shows a text through one of those buffers, flash_wrap being [garage + 0x18]
void SetPersistentFlashStr(X86Context& ctx, uint32_t garage, uint32_t flash_wrap, uint32_t var_name_va,
                           uint32_t buf_off, size_t buf_cap, const char* text);

// Gives the frame of a menu's icon clip that only wipes the icon before it the drawing of another frame
void FillEmptyIcon(uint32_t clip, uint32_t frame, uint32_t like);

}  // namespace garage_flash
