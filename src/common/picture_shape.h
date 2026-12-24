#pragma once

// How wide the game's picture is for its height.
namespace picture_shape {

inline bool g_ultrawide = true;  // the setting: wider than the console's 16:9 when the screen is

void Fix();      // from the screen as it is now; the game keeps the answer until it closes
float Get();     // any thread
bool Wider();    // than the console's
bool Changed();  // since Fix: the setting or the screen would give another one, at the next start

}  // namespace picture_shape
