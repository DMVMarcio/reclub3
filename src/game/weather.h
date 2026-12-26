#pragma once
#include <cstddef>

#include "xdk/hle.h"

// The weather the game has set for the city.
namespace weather {

enum Kind { kClear, kCloudy, kRainy, kKinds };

inline Kind Now() {
    constexpr uint32_t kConditions = 0x53F2E0, kWeather = 0x8;
    uint32_t conditions = kernel::R32(kConditions), kind = conditions ? kernel::R32(conditions + kWeather) : 0;
    return kind < kKinds ? Kind(kind) : kClear;
}

// seconds of play, which stand still in a pause
inline float Seconds() { return kernel::G<float>(0x53475C); }

// one value for each
inline float Of(const float (&values)[kKinds]) { return values[Now()]; }

}  // namespace weather
