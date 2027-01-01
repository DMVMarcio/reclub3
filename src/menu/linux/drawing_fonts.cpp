// The letters of the gauges and of the first windows: Barlow, for the Arial that Windows has
#include <gdiplus.h>

#include "menu/fonts.h"

namespace {

[[maybe_unused]] const bool g_added = [] {
    Gdiplus::AddFont(L"Arial", fonts::SemiBold());
    Gdiplus::AddFont(L"Arial Black", fonts::SemiBold());
    return true;
}();

}  // namespace
