#pragma once
#include <windows.h>

inline UINT timeBeginPeriod(UINT) { return 0; }  // sleeps are fine already
inline UINT timeEndPeriod(UINT) { return 0; }
