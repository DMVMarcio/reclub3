#pragma once
#include <cstddef>

#include "xdk/hle.h"

// The weather the game has set for the city, and how it goes on from there: the game keeps one for as long as a city is
// loaded, and with g_changing_rain the rain of a wet night stops and comes back, and showers pass on a cloudy one.
namespace weather {

enum Kind { kClear, kCloudy, kRainy, kKinds };

inline Kind Now() {
    constexpr uint32_t kConditions = 0x53F2E0, kWeather = 0x8;
    uint32_t conditions = kernel::R32(kConditions), kind = conditions ? kernel::R32(conditions + kWeather) : 0;
    return kind < kKinds ? Kind(kind) : kClear;
}

// seconds of play, which stand still in a pause
inline float Seconds() { return kernel::G<float>(0x53475C); }

// what a mod asks for of the next cities, over what the game draws: an hour and a kind, -1 for the game's own
inline int g_next_hour = -1, g_next_kind = -1;

bool Changes();  // whether it does so in this city
void Step();     // a view begins

// All from 0 to 1, and the game's own weather when it does not change
float Falls();                            // how hard it rains
float Ground();                           // how wet the streets are
float Cars();                             // and cars, which dry sooner
float Spots();                            // 1 where the first drops make the ground wet, 0 where it dries
float Of(const float (&values)[kKinds]);  // one value for each kind, and between two as the sky changes

}  // namespace weather
