#include "common/close_game.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "app/app.h"

void CloseGame() { PostMessageW(static_cast<HWND>(app::Window()), WM_CLOSE, 0, 0); }
