#pragma once

// How wide the game's picture is for its height.
namespace picture_shape {

inline bool g_ultrawide = true;  // the setting: wider than the console's 16:9 when the screen is
inline bool g_fill = true;       // the setting: a picture of the city takes the whole window, whatever its shape

void Fix();      // from the screen as it is now; the game keeps the answer until it closes
float Get();     // any thread
bool Wider();    // than the console's
float Window();  // the one that fills the window as it is now, within what the display and menus can be stretched by
void Show(float shape);  // render thread: of the frame about to be shown, 0 for the game's own
float Shown();           // any thread
bool Changed();          // since Fix: the setting or the screen would give another one, at the next start

}  // namespace picture_shape
