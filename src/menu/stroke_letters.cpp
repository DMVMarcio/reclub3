#include "menu/stroke_letters.h"

namespace stroke_letters {

namespace {

using shapes::Line;

constexpr float kGap = 0.30f;  // between two letters, of the height

struct Letter {
    char letter;
    float width;                // of its height
    std::vector<Line> strokes;  // from 0 to 1
};

const Letter& Find(char c) {
    static const std::vector<Letter> letters = {
        {'A', 0.86f, {{{0, 1}, {0.5f, 0}, {1, 1}}, {{0.26f, 0.66f}, {0.74f, 0.66f}}}},
        {'B',
         0.70f,
         {{{0, 0.5f},
           {0.68f, 0.5f},
           {0.92f, 0.36f},
           {0.92f, 0.14f},
           {0.68f, 0},
           {0, 0},
           {0, 1},
           {0.72f, 1},
           {1, 0.86f},
           {1, 0.64f},
           {0.72f, 0.5f}}}},
        {'X', 0.80f, {{{0, 0}, {1, 1}}, {{1, 0}, {0, 1}}}},
        {'Y', 0.82f, {{{0, 0}, {0.5f, 0.5f}, {1, 0}}, {{0.5f, 0.5f}, {0.5f, 1}}}},
        {'L', 0.58f, {{{0, 0}, {0, 1}, {1, 1}}}},
        {'R',
         0.70f,
         {{{0, 1}, {0, 0}, {0.70f, 0}, {1, 0.15f}, {1, 0.40f}, {0.70f, 0.55f}, {0, 0.55f}}, {{0.55f, 0.55f}, {1, 1}}}},
        {'T', 0.76f, {{{0, 0}, {1, 0}}, {{0.5f, 0}, {0.5f, 1}}}},
        {'D', 0.72f, {{{0, 0}, {0.55f, 0}, {0.88f, 0.2f}, {1, 0.5f}, {0.88f, 0.8f}, {0.55f, 1}, {0, 1}, {0, 0}}}},
        {'G',
         0.76f,
         {{{1, 0.2f},
           {0.8f, 0.04f},
           {0.5f, 0},
           {0.2f, 0.08f},
           {0, 0.34f},
           {0, 0.66f},
           {0.2f, 0.92f},
           {0.5f, 1},
           {0.8f, 0.96f},
           {1, 0.82f},
           {1, 0.54f},
           {0.6f, 0.54f}}}},
        {'I', 0.02f, {{{0, 0}, {0, 1}}}},
        {'1', 0.34f, {{{0, 0.2f}, {1, 0}, {1, 1}}}},
        {'2', 0.64f, {{{0, 0.2f}, {0.25f, 0}, {0.75f, 0}, {1, 0.2f}, {1, 0.42f}, {0, 1}, {1, 1}}}},
        {'s',
         0.46f,
         {{{1, 0.44f},
           {0.75f, 0.34f},
           {0.25f, 0.34f},
           {0, 0.46f},
           {0.1f, 0.60f},
           {0.9f, 0.72f},
           {1, 0.88f},
           {0.75f, 1},
           {0.25f, 1},
           {0, 0.90f}}}},
        {'x', 0.50f, {{{0, 0.34f}, {1, 1}}, {{1, 0.34f}, {0, 1}}}},
        {'d',
         0.50f,
         {{{1, 0}, {1, 1}},
          {{1, 0.46f}, {0.7f, 0.34f}, {0.3f, 0.36f}, {0, 0.54f}, {0, 0.82f}, {0.3f, 1}, {0.7f, 1}, {1, 0.88f}}}},
    };
    for (const Letter& l : letters)
        if (l.letter == c) return l;
    return letters.front();
}

}  // namespace

float Width(std::string_view text) {
    float wide = -kGap;
    for (char c : text) wide += Find(c).width + kGap;
    return wide;
}

std::vector<Line> Lines(std::string_view text, shapes::Point middle, float height) {
    std::vector<Line> out;
    float x = middle.x - Width(text) * height / 2, y = middle.y - height / 2;
    for (char c : text) {
        const Letter& l = Find(c);
        for (const Line& stroke : l.strokes) {
            Line on;
            for (shapes::Point p : stroke) on.push_back({x + p.x * l.width * height, y + p.y * height});
            out.push_back(on);
        }
        x += (l.width + kGap) * height;
    }
    return out;
}

}  // namespace stroke_letters
