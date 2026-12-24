#include "input/controls.h"

#include <algorithm>
#include <cmath>

namespace controls {

namespace {

constexpr int16_t input::Pad::* kAxes[] = {&input::Pad::lx, &input::Pad::ly, &input::Pad::rx, &input::Pad::ry};

}  // namespace

size_t Index(std::string_view id) {
    auto at = std::find_if(kAll.begin(), kAll.end(), [&](const Control& c) { return id == c.id; });
    return size_t(at - kAll.begin());
}

float Amount(const input::Pad& pad, size_t control) {
    const Control& c = kAll[control];
    if (c.kind == Digital) return pad.buttons >> c.index & 1 ? 1.0f : 0.0f;
    if (c.kind == Analog) return pad.analog[c.index] / 255.0f;
    int along = pad.*kAxes[c.index] * c.sign;
    return std::clamp(along / 32767.0f, 0.0f, 1.0f);
}

void Press(input::Pad& pad, size_t control, float amount) {
    const Control& c = kAll[control];
    if (c.kind == Digital) {
        if (amount >= 0.5f) pad.buttons |= uint16_t(1u << c.index);
    } else if (c.kind == Analog) {
        pad.analog[c.index] = std::max(pad.analog[c.index], uint8_t(std::lround(amount * 255.0f)));
    } else {
        int moved = pad.*kAxes[c.index] + c.sign * int(std::lround(amount * 32767.0f));
        pad.*kAxes[c.index] = int16_t(std::clamp(moved, -32768, 32767));
    }
}

}  // namespace controls
