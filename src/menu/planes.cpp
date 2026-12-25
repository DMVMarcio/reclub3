#include "menu/planes.h"

#include <algorithm>
#include <cmath>

namespace planes {

Plane Enlarge(const Plane& from, int finer, Weights weights) {
    Plane wide(from.w * finer, from.h), out(wide.w, from.h * finer);
    struct Column {
        std::array<int, 4> from;
        std::array<float, 4> weights;
    };
    std::vector<Column> columns(size_t(wide.w));
    for (int x = 0; x < wide.w; x++) {
        float at = Middle(x, finer);
        int left = int(std::floor(at));
        Column& c = columns[size_t(x)];
        c.weights = weights(at - float(left));
        for (int i = 0; i < 4; i++) c.from[size_t(i)] = std::clamp(left + i - 1, 0, from.w - 1);
    }
    for (int y = 0; y < from.h; y++) {
        const float* row = from.Row(y);
        float* to = wide.Row(y);
        for (const auto& [c, w] : columns)
            *to++ = row[c[0]] * w[0] + row[c[1]] * w[1] + row[c[2]] * w[2] + row[c[3]] * w[3];
    }
    for (int y = 0; y < out.h; y++) {
        float at = Middle(y, finer);
        int top = int(std::floor(at));
        std::array<float, 4> w = weights(at - float(top));
        std::array<const float*, 4> r;
        for (int i = 0; i < 4; i++) r[size_t(i)] = wide.Row(std::clamp(top + i - 1, 0, from.h - 1));
        float* to = out.Row(y);
        for (int x = 0; x < out.w; x++) to[x] = r[0][x] * w[0] + r[1][x] * w[1] + r[2][x] * w[2] + r[3][x] * w[3];
    }
    return out;
}

std::array<float, 4> Straight(float f) { return {0, 1 - f, f, 0}; }

std::array<float, 4> Curve(float f) {
    return {((-0.5f * f + 1) * f - 0.5f) * f, (1.5f * f - 2.5f) * f * f + 1, ((-1.5f * f + 2) * f + 0.5f) * f,
            (0.5f * f - 0.5f) * f * f};
}

Plane Reduce(const Plane& from, int finer) {
    Plane out(from.w / finer, from.h / finer);
    const float part = 1.0f / float(finer * finer);
    for (int y = 0; y < from.h; y++) {
        const float* row = from.Row(y);
        float* to = out.Row(y / finer);
        for (int x = 0; x < out.w; x++)
            for (int i = 0; i < finer; i++) to[x] += row[x * finer + i] * part;
    }
    return out;
}

void Smooth(Plane& p, float wide) {
    const int reach = std::max(1, int(std::ceil(2.5f * wide)));
    std::vector<float> bell(size_t(reach) + 1);
    float sum = 0;
    for (int i = 0; i <= reach; i++) {
        bell[size_t(i)] = std::exp(-0.5f * float(i * i) / (wide * wide));
        sum += bell[size_t(i)] * (i ? 2 : 1);
    }
    for (float& b : bell) b /= sum;
    Plane across(p.w, p.h);
    std::vector<float> padded(size_t(p.w + 2 * reach));
    for (int y = 0; y < p.h; y++) {
        const float* row = p.Row(y);
        std::fill_n(padded.begin(), reach, row[0]);
        std::copy_n(row, p.w, padded.begin() + reach);
        std::fill_n(padded.end() - reach, reach, row[p.w - 1]);
        const float* middle = &padded[size_t(reach)];
        float* to = across.Row(y);
        for (int x = 0; x < p.w; x++) to[x] = middle[x] * bell[0];
        for (int i = 1; i <= reach; i++)
            for (int x = 0; x < p.w; x++) to[x] += (middle[x - i] + middle[x + i]) * bell[size_t(i)];
    }
    for (int y = 0; y < p.h; y++) {
        const float* row = across.Row(y);
        float* to = p.Row(y);
        for (int x = 0; x < p.w; x++) to[x] = row[x] * bell[0];
        for (int i = 1; i <= reach; i++) {
            const float *above = across.Row(std::max(y - i, 0)), *below = across.Row(std::min(y + i, p.h - 1));
            for (int x = 0; x < p.w; x++) to[x] += (above[x] + below[x]) * bell[size_t(i)];
        }
    }
}

void PutRight(Plane& fine, const Plane& page, int finer, float smooth) {
    Plane wrong = Reduce(fine, finer);
    for (size_t i = 0; i < wrong.at.size(); i++) wrong.at[i] = page.at[i] - wrong.at[i];
    Plane right = Enlarge(wrong, finer, Straight);
    if (smooth > 0) Smooth(right, smooth);
    for (size_t i = 0; i < fine.at.size(); i++) fine.at[i] += right.at[i];
}

}  // namespace planes
