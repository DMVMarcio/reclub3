#pragma once
#include <windows.h>

#define GET_X_LPARAM(l) (int(int16_t(LOWORD(l))))
#define GET_Y_LPARAM(l) (int(int16_t(HIWORD(l))))
