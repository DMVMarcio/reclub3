#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

// How far a point is from a shape, for the small pictures of keys and buttons painted pixel by pixel.
namespace shapes {

struct Point {
    float x, y;
};
using Line = std::vector<Point>;

inline float ToSegment(Point p, Point a, Point b) {
    float dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
    float t = length > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.0f, 1.0f) : 0;
    return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

inline float ToLines(Point p, const std::vector<Line>& lines) {
    float distance = 1e9f;
    for (const Line& line : lines)
        for (size_t i = 1; i < line.size(); i++) distance = std::min(distance, ToSegment(p, line[i - 1], line[i]));
    return distance;
}

// the same to broad lines with straight ends, as a printed letter has
inline float ToLetter(Point p, const std::vector<Line>& lines) {
    float distance = 1e9f;
    auto past = [&](Point end, Point before) {  // the end of a line, for a point beyond it
        float dx = end.x - before.x, dy = end.y - before.y, length = std::hypot(dx, dy);
        float along = ((p.x - end.x) * dx + (p.y - end.y) * dy) / length;
        if (along > 0)
            distance = std::min(distance, std::max(along, std::abs((p.x - end.x) * dy - (p.y - end.y) * dx) / length));
    };
    for (const Line& line : lines) {
        if (line.front().x == line.back().x && line.front().y == line.back().y) continue;
        past(line.front(), line[1]);
        past(line.back(), line[line.size() - 2]);
    }
    return std::min(distance, ToLines(p, lines));
}

// to the edge of a box around the middle, negative inside
inline float ToBox(Point p, float half_w, float half_h, float radius) {
    float x = std::abs(p.x) - half_w + radius, y = std::abs(p.y) - half_h + radius;
    return std::hypot(std::max(x, 0.0f), std::max(y, 0.0f)) + std::min(std::max(x, y), 0.0f) - radius;
}

inline float Covered(float distance) {
    return std::clamp(0.5f - distance, 0.0f, 1.0f);
}  // of a pixel, by one in pixels

}  // namespace shapes
