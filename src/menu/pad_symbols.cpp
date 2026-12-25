#include "menu/pad_symbols.h"

#include <cmath>

#include "input/pad_signs.h"

namespace pad_symbols {

using shapes::Line;

const std::vector<Line>& Strokes(std::string_view id) {
    static const std::vector<Line> kCross = {{{-0.42f, -0.42f}, {0.42f, 0.42f}}, {{0.42f, -0.42f}, {-0.42f, 0.42f}}};
    // closed ones begin in the middle of a side, where no corner shows it
    static const std::vector<Line> kSquare = {
        {{0, 0.41f}, {0.41f, 0.41f}, {0.41f, -0.41f}, {-0.41f, -0.41f}, {-0.41f, 0.41f}, {0, 0.41f}}};
    static const std::vector<Line> kTriangle = {{{0, 0.32f}, {-0.50f, 0.32f}, {0, -0.55f}, {0.50f, 0.32f}, {0, 0.32f}}};
    static const std::vector<Line> kCircle = [] {
        Line line;
        constexpr int kSides = 32;
        for (int i = 0; i <= kSides; i++) {
            float angle = float(i) * 6.2831853f / kSides;
            line.push_back({0.48f * std::cos(angle), 0.48f * std::sin(angle)});
        }
        return std::vector<Line>{line};
    }();
    // the lines of Options and the rays of Share and Create
    static const std::vector<Line> kOptions = {
        {{-0.4f, -0.28f}, {0.4f, -0.28f}}, {{-0.4f, 0}, {0.4f, 0}}, {{-0.4f, 0.28f}, {0.4f, 0.28f}}};
    static const std::vector<Line> kCreate = {
        {{0, 0.02f}, {0, -0.46f}}, {{-0.22f, 0.16f}, {-0.50f, -0.24f}}, {{0.22f, 0.16f}, {0.50f, -0.24f}}};
    // Start and Select of the older ones
    static const std::vector<Line> kStart = {{{-0.28f, 0}, {-0.28f, 0.36f}, {0.42f, 0}, {-0.28f, -0.36f}, {-0.28f, 0}}};
    static const std::vector<Line> kSelect = {
        {{0, 0.20f}, {0.45f, 0.20f}, {0.45f, -0.20f}, {-0.45f, -0.20f}, {-0.45f, 0.20f}, {0, 0.20f}}};
    const bool old = pad_signs::Shown() == input::Kind::PlayStation3;
    if (id == "a") return kCross;
    if (id == "b") return kCircle;
    if (id == "x") return kSquare;
    if (id == "y") return kTriangle;
    if (id == "start") return old ? kStart : kOptions;
    return old ? kSelect : kCreate;
}

uint32_t Color(std::string_view id) {
    if (id == "a") return 0x86A6F0;
    if (id == "b") return 0xF06A64;
    if (id == "x") return 0xE68CCB;
    if (id == "y") return 0x4CCBA2;
    return 0xECECEC;
}

}  // namespace pad_symbols
