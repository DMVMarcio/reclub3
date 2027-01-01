// <gdiplus.h> of linux/include: how much of each pixel a shape covers, then its colour over what is there
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <numbers>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <imstb_truetype.h>
#pragma clang diagnostic pop

namespace Gdiplus {

namespace {

std::map<std::wstring, stbtt_fontinfo>& Fonts() {
    static std::map<std::wstring, stbtt_fontinfo> fonts;
    return fonts;
}
const stbtt_fontinfo* g_first = nullptr;

int Steps(REAL radius) { return std::clamp(int(std::sqrt(std::abs(radius)) * 12), 24, 360); }

void Ring(std::vector<PointF>& to, PointF at, REAL rx, REAL ry, REAL from, REAL to_angle, int steps) {
    for (int i = 0; i <= steps; i++) {
        const REAL a = from + (to_angle - from) * REAL(i) / REAL(steps);
        to.emplace_back(at.X + rx * std::cos(a), at.Y + ry * std::sin(a));
    }
}

// all pieces of a stroke go around the same way, so that they add up where they meet
std::vector<PointF> Turned(std::vector<PointF> shape) {
    REAL area = 0;
    for (size_t i = 0; i < shape.size(); i++) {
        const PointF &a = shape[i], &b = shape[(i + 1) % shape.size()];
        area += a.X * b.Y - b.X * a.Y;
    }
    if (area < 0) std::ranges::reverse(shape);
    return shape;
}

void Stroke(Outline& to, PointF a, PointF b, REAL half) {
    const REAL x = b.X - a.X, y = b.Y - a.Y, length = std::hypot(x, y);
    if (length <= 0) return;
    const REAL nx = -y / length * half, ny = x / length * half;
    to.push_back(Turned({{a.X + nx, a.Y + ny}, {b.X + nx, b.Y + ny}, {b.X - nx, b.Y - ny}, {a.X - nx, a.Y - ny}}));
}

void Dot(Outline& to, PointF at, REAL radius) {
    std::vector<PointF> shape;
    Ring(shape, at, radius, radius, 0, 2 * std::numbers::pi_v<REAL>, 16);
    to.push_back(Turned(std::move(shape)));
}

// The covered part of every pixel: each edge leaves what it adds to the pixels right of it, and a sum along the row
// does the rest
class Coverage {
public:
    Coverage(int x, int y, int w, int h) : x_(x), y_(y), w_(w), h_(h), sums_(size_t(w + 2) * size_t(h)) {}

    void Edge(PointF a, PointF b) {
        if (a.Y == b.Y) return;
        REAL way = 1;
        if (a.Y > b.Y) std::swap(a, b), way = -1;
        const REAL slope = (b.X - a.X) / (b.Y - a.Y);
        const int first = std::max(0, int(std::floor(a.Y)) - y_), last = std::min(h_, int(std::ceil(b.Y)) - y_);
        for (int row = first; row < last; row++) {
            const REAL top = std::max(a.Y, REAL(row + y_)), bottom = std::min(b.Y, REAL(row + y_ + 1));
            if (bottom <= top) continue;
            const REAL high = (bottom - top) * way;
            const auto inside = [&](REAL y) { return std::clamp(a.X + (y - a.Y) * slope - REAL(x_), 0.0f, REAL(w_)); };
            REAL from = inside(top), to = inside(bottom);
            if (from > to) std::swap(from, to);
            Row(&sums_[size_t(row) * size_t(w_ + 2)], from, to, high);
        }
    }
    template <class Each>
    void All(Each each) const {
        for (int row = 0; row < h_; row++) {
            REAL sum = 0;
            for (int i = 0; i < w_; i++) {
                sum += sums_[size_t(row) * size_t(w_ + 2) + size_t(i)];
                if (const REAL part = std::min(std::abs(sum), 1.0f); part > 1.0f / 512) each(x_ + i, y_ + row, part);
            }
        }
    }

private:
    static void Row(REAL* row, REAL from, REAL to, REAL high) {
        const int first = int(from), last = int(to);
        if (first == last) {
            const REAL right = (from + to) / 2 - REAL(first);
            row[first] += high * (1 - right);
            row[first + 1] += high * right;
            return;
        }
        // what is covered up to x grows as the edge goes over the pixels
        const REAL each = high / (to - from);
        REAL before = 0;
        for (int i = first; i <= last; i++) {
            const REAL l = std::max(from, REAL(i)), r = std::min(to, REAL(i + 1));
            const REAL part = (r - l) * each;  // of the height, in this pixel
            const REAL mean = (l + r) / 2 - REAL(i);
            row[i] += part * (1 - mean);
            row[i + 1] += part * mean;
            before += part;
        }
    }

    int x_, y_, w_, h_;
    std::vector<REAL> sums_;
};

}  // namespace

void AddFont(const wchar_t* family, std::span<const unsigned char> ttf) {
    stbtt_fontinfo info{};
    if (!stbtt_InitFont(&info, ttf.data(), stbtt_GetFontOffsetForIndex(ttf.data(), 0))) return;
    stbtt_fontinfo& kept = Fonts()[family] = info;
    if (!g_first) g_first = &kept;
}

FontFamily::FontFamily(const wchar_t* name) {
    const auto found = Fonts().find(name);
    if (found != Fonts().end()) font_ = &found->second;
}

void GraphicsPath::AddString(const wchar_t* text, INT size, const FontFamily* family, INT, REAL em, PointF at, const StringFormat*) {
    const auto* font = family && family->font_ ? static_cast<const stbtt_fontinfo*>(family->font_) : g_first;
    if (!font) return;
    const REAL scale = stbtt_ScaleForMappingEmToPixels(font, em);
    int ascent, descent, gap;
    stbtt_GetFontVMetrics(font, &ascent, &descent, &gap);
    REAL x = at.X;
    const REAL base = at.Y + REAL(ascent) * scale;
    for (INT i = 0; i < size; i++) {
        const int letter = int(text[i]);
        stbtt_vertex* vertices = nullptr;
        const int count = stbtt_GetCodepointShape(font, letter, &vertices);
        PointF last;
        const auto place = [&](REAL px, REAL py) { return PointF{x + px * scale, base - py * scale}; };
        for (int v = 0; v < count; v++) {
            const stbtt_vertex& k = vertices[v];
            const PointF to{REAL(k.x), REAL(k.y)}, c{REAL(k.cx), REAL(k.cy)}, d{REAL(k.cx1), REAL(k.cy1)};
            constexpr int kSteps = 12;
            if (k.type == STBTT_vmove) {
                outline_.push_back({place(to.X, to.Y)});
            } else if (k.type == STBTT_vline) {
                outline_.back().push_back(place(to.X, to.Y));
            } else {
                for (int s = 1; s <= kSteps; s++) {
                    const REAL t = REAL(s) / kSteps, u = 1 - t;
                    const auto curve = [&](REAL p0, REAL p1, REAL p2, REAL p3) {
                        return k.type == STBTT_vcurve ? u * u * p0 + 2 * u * t * p1 + t * t * p3
                                                      : u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3;
                    };
                    outline_.back().push_back(place(curve(last.X, c.X, d.X, to.X), curve(last.Y, c.Y, d.Y, to.Y)));
                }
            }
            last = to;
        }
        stbtt_FreeShape(font, vertices);
        int advance, left;
        stbtt_GetCodepointHMetrics(font, letter, &advance, &left);
        x += REAL(advance + (i + 1 < size ? stbtt_GetCodepointKernAdvance(font, letter, int(text[i + 1])) : 0)) * scale;
    }
}

void GraphicsPath::GetBounds(RectF* box) const {
    REAL x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const auto& shape : outline_)
        for (const PointF& p : shape) x0 = std::min(x0, p.X), y0 = std::min(y0, p.Y), x1 = std::max(x1, p.X), y1 = std::max(y1, p.Y);
    *box = x0 > x1 ? RectF{0, 0, 1, 1} : RectF{x0, y0, x1 - x0, y1 - y0};
}

void GraphicsPath::Transform(const Matrix* by) {
    const REAL* m = by->m;
    for (auto& shape : outline_)
        for (PointF& p : shape) p = {p.X * m[0] + p.Y * m[2] + m[4], p.X * m[1] + p.Y * m[3] + m[5]};
}

Color LinearGradientBrush::At(REAL x, REAL y) const {
    const REAL dx = to_.X - from_.X, dy = to_.Y - from_.Y, whole = dx * dx + dy * dy;
    REAL t = whole > 0 ? ((x - from_.X) * dx + (y - from_.Y) * dy) / whole : 0;
    t = std::abs(t - 2 * std::floor(t / 2 + 0.5f));  // there and back again
    size_t i = 1;
    while (i + 1 < places_.size() && t > places_[i]) i++;
    const REAL span = places_[i] - places_[i - 1];
    const REAL part = span > 0 ? std::clamp((t - places_[i - 1]) / span, 0.0f, 1.0f) : 1;
    const Color &a = colors_[i - 1], &b = colors_[i];
    const auto mix = [part](BYTE from, BYTE to) { return BYTE(std::lround(REAL(from) + (REAL(to) - REAL(from)) * part)); };
    return {mix(a.a, b.a), mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b)};
}

int Bitmap::LockBits(const Rect*, UINT, int, BitmapData* data) const {
    for (INT y = 0; y < h_; y++)
        std::memcpy(static_cast<char*>(data->Scan0) + ptrdiff_t(y) * data->Stride, &pixels_[size_t(y) * size_t(w_)], size_t(w_) * 4);
    return 0;
}

void Graphics::Fill(const Brush& brush, const Outline& outline) {
    REAL x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const auto& shape : outline)
        for (const PointF& p : shape)
            x0 = std::min(x0, p.X * sx_), y0 = std::min(y0, p.Y * sy_), x1 = std::max(x1, p.X * sx_), y1 = std::max(y1, p.Y * sy_);
    const int left = std::max(0, int(std::floor(x0))), top = std::max(0, int(std::floor(y0)));
    const int right = std::min(to_.w_, int(std::ceil(x1))), bottom = std::min(to_.h_, int(std::ceil(y1)));
    if (x0 > x1 || left >= right || top >= bottom) return;
    Coverage cover(left, top, right - left, bottom - top);
    for (const auto& shape : outline)
        for (size_t i = 0; i < shape.size(); i++) {
            const PointF &a = shape[i], &b = shape[(i + 1) % shape.size()];
            cover.Edge({a.X * sx_, a.Y * sy_}, {b.X * sx_, b.Y * sy_});
        }
    cover.All([&](int x, int y, REAL part) {
        const Color ink = brush.At((REAL(x) + 0.5f) / sx_, (REAL(y) + 0.5f) / sy_);
        uint32_t& pixel = to_.pixels_[size_t(y) * size_t(to_.w_) + size_t(x)];
        const REAL over = REAL(ink.a) / 255 * part, under = REAL(pixel >> 24) / 255 * (1 - over), all = over + under;
        if (all <= 0) return;
        const auto mix = [&](BYTE top_one, int shift) {
            const REAL value = (REAL(top_one) * over + REAL(pixel >> shift & 255) * under) / all;
            return uint32_t(std::lround(value)) << shift;
        };
        pixel = uint32_t(std::lround(all * 255)) << 24 | mix(ink.r, 16) | mix(ink.g, 8) | mix(ink.b, 0);
    });
}

void Graphics::FillEllipse(const Brush* brush, REAL x, REAL y, REAL w, REAL h) {
    std::vector<PointF> shape;
    Ring(shape, {x + w / 2, y + h / 2}, w / 2, h / 2, 0, 2 * std::numbers::pi_v<REAL>, Steps(w / 2 * sx_));
    Fill(*brush, {shape});
}

void Graphics::FillRectangle(const Brush* brush, REAL x, REAL y, REAL w, REAL h) {
    Fill(*brush, {{{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}});
}

void Graphics::FillPolygon(const Brush* brush, const PointF* points, INT count) {
    Fill(*brush, {std::vector<PointF>(points, points + count)});
}

void Graphics::DrawArc(const Pen* pen, REAL x, REAL y, REAL w, REAL h, REAL start, REAL sweep) {
    constexpr REAL kPart = std::numbers::pi_v<REAL> / 180;
    const PointF at{x + w / 2, y + h / 2};
    const REAL half = pen->width_ / 2, from = start * kPart, to = (start + sweep) * kPart;
    const int steps = std::max(2, int(REAL(Steps(w / 2 * sx_)) * std::min(std::abs(sweep) / 360, 1.0f)));
    std::vector<PointF> outer, inner;
    Ring(outer, at, w / 2 + half, h / 2 + half, from, to, steps);
    Ring(inner, at, std::max(w / 2 - half, 0.0f), std::max(h / 2 - half, 0.0f), to, from, steps);
    if (std::abs(sweep) >= 360) return Fill(pen->Ink(), {outer, inner});
    outer.insert(outer.end(), inner.begin(), inner.end());
    Fill(pen->Ink(), {outer});
}

void Graphics::DrawLine(const Pen* pen, PointF a, PointF b) {
    const PointF points[] = {a, b};
    DrawLines(pen, points, 2);
}

void Graphics::DrawLines(const Pen* pen, const PointF* points, INT count) {
    Outline outline;
    const REAL half = pen->width_ / 2;
    for (INT i = 0; i + 1 < count; i++) Stroke(outline, points[i], points[i + 1], half);
    for (INT i = 0; pen->round_ && i < count; i++) Dot(outline, points[i], half);
    Fill(pen->Ink(), outline);
}

void Graphics::DrawPath(const Pen* pen, const GraphicsPath* path) {
    Outline outline;
    for (const auto& shape : path->outline_)
        for (size_t i = 0; i < shape.size(); i++) {
            Stroke(outline, shape[i], shape[(i + 1) % shape.size()], pen->width_ / 2);
            Dot(outline, shape[i], pen->width_ / 2);
        }
    Fill(pen->Ink(), outline);
}

}  // namespace Gdiplus
