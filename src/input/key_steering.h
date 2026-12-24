#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>

// The way of a steering wheel moved by keys, which are down or up where the console's stick has everything between: it
// turns while a key is held and comes back once it is let go.
class KeySteering {
public:
    // wanted: -1, 0 or 1, what the keys say now. Returns how far the wheel is, -1 to 1
    float Turn(float wanted) {
        using Clock = std::chrono::steady_clock;
        constexpr float kLongest = 0.1f;  // seconds between two readings, after a stop such as a loading
        Clock::time_point now = Clock::now();
        float time = std::min(std::chrono::duration<float>(now - last_).count(), kLongest);
        last_ = now;
        // away from the middle, whole in a quarter of a second; back to it, much faster, or a change of side would lag
        constexpr float kAway = 2.8f, kBack = 9.0f;
        // a tap must move the car, and the game ignores the first part of a stick's way
        constexpr float kFirst = 0.3f;
        if (at_ != 0 && at_ * wanted <= 0) {
            float left = std::abs(at_) - kBack * time;
            at_ = left > 0 ? std::copysign(left, at_) : 0;
        }
        if (wanted != 0 && at_ * wanted >= 0)
            at_ = wanted * std::min(1.0f, std::max(std::abs(at_) + kAway * time, kFirst));
        return at_;
    }

private:
    std::chrono::steady_clock::time_point last_{};
    float at_ = 0;
};
