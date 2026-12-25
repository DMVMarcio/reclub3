#pragma once

// The picture behind the launcher: a wet avenue at night, with the lights of the traffic drawn out along it. All of it
// is computed, nothing comes from the game.
namespace launcher::scene {

void Start();  // the shader is made on a thread of its own, and the picture comes up when it is ready
// behind: 0 on the first page, 1 where there is something to read over it. rush: 0 to 1, as the game starts
void Draw(float width, float height, float behind, float rush);
void Stop();

}  // namespace launcher::scene
