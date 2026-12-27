#pragma once
#include <array>

#include "game/scene.h"
#include "xdk/hle.h"

// What a test run sees, whatever the game would show. Only for runs, by environment variables:
//   MC3_SKY="1 2"  the hour (0 dawn, 1 midnight, 2 dusk) and the weather (0 clear, 1 cloudy, 2 rain) of the city
//   MC3_LOOK="yaw,pitch,up,back,side;..."  the camera, from the player's car, two seconds for each; radians and metres.
//     With "@speed" behind, up, back and side are a place in the city, and it flies on from there at that speed. A yaw
//     over 50 counts from 100 as the direction of the sun or the moon
//   MC3_LOOK_AT="3"  seconds after the city is there at which that begins
//   MC3_HURT="1.6 2"  how much the player's car is dented and scratched two seconds after the city is there; the game keeps half
namespace test_views {

// across, up, back and place of the camera at this moment
bool Look(const scene::Vec3& car, std::array<scene::Vec3, 4>& view);

void Hurt(X86Context& ctx);  // once per picture

}  // namespace test_views
