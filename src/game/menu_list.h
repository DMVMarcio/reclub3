#pragma once
#include "xdk/hle.h"

// The lists that the game's menus are made of. Where the original drops what is pressed while the selection slides to
// the next row, here each press moves it at once.
namespace menu_list {

// of a list
constexpr uint32_t kLeft = 0x4C, kTop = 0x50, kHeight = 0x5C, kRowHeight = 0x60;
constexpr uint32_t kColumns = 0x58, kColumnSize = 0x18, kColumnWidth = 4, kColumnCount = 0x234;
constexpr uint32_t kColumnTextOffset = 0xC;                // how far below the top of its row a column's text is drawn
constexpr uint32_t kColumnNames = 0x244, kNameSize = 0xC;  // a column without a name, a word of 0 here, has no text
constexpr uint32_t kTextZoom = 0x64;
constexpr uint32_t kRowsAPage = 0x230, kRowCount = 0x238, kRows = 0x248, kRowSize = 0x10, kRowFlags = 0xC;
constexpr uint32_t kNotSelectable = 1, kSteps = 2;  // kSteps: left and right change it
constexpr uint32_t kPage = 0x25C, kSelected = 0x268, kPageSize = 0x10;
constexpr uint32_t kMoving = 0x300, kStepsLeft = 0x334;
enum Movement : uint32_t { kStill = 0, kToPrevious = 1, kToNext = 2 };  // more: it opens or closes

uint32_t Selected(uint32_t list);
uint32_t RowFlags(uint32_t list, uint32_t row);  // of the page shown

bool Settled(uint32_t list);                                // it neither opens nor closes
void Select(X86Context& ctx, uint32_t list, uint32_t row);  // at once, as if the player had gone there

}  // namespace menu_list
