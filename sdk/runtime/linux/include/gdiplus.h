#pragma once
// What the drawings of this program use of GDI+, over linux/drawing.cpp: shapes with smooth edges on a picture in
// memory. Letters come from the fonts the program gives with Gdiplus::AddFont, as there is no Arial to count on.
#include <windows.h>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#define PixelFormat32bppARGB 0x26200A

namespace Gdiplus {

using REAL = float;

struct PointF {
    REAL X = 0, Y = 0;
    PointF() = default;
    PointF(REAL x, REAL y) : X(x), Y(y) {}
};
struct RectF {
    REAL X = 0, Y = 0, Width = 0, Height = 0;
};
struct Rect {
    INT X, Y, Width, Height;
    Rect(INT x, INT y, INT w, INT h) : X(x), Y(y), Width(w), Height(h) {}
};
struct Color {
    BYTE a = 255, r = 0, g = 0, b = 0;
    Color() = default;
    Color(BYTE alpha, BYTE red, BYTE green, BYTE blue) : a(alpha), r(red), g(green), b(blue) {}
};

enum { SmoothingModeAntiAlias = 4, PixelOffsetModeHalf = 4, WrapModeTileFlipXY = 3, LineJoinRound = 2, LineCapRound = 2 };
enum { FontStyleRegular = 0, FontStyleBold = 1, ImageLockModeRead = 1, ImageLockModeUserInputBuf = 4 };

struct GdiplusStartupInput {};
inline int GdiplusStartup(ULONG_PTR* token, const GdiplusStartupInput*, void*) { return *token = 1, 0; }

// the bytes stay where they are; the first is also what any other name gets
void AddFont(const wchar_t* family, std::span<const unsigned char> ttf);

class FontFamily {
public:
    explicit FontFamily(const wchar_t* name);
    bool IsAvailable() const { return font_ != nullptr; }
    const void* font_ = nullptr;
};
struct StringFormat {
    static const StringFormat* GenericTypographic() { return nullptr; }
};

using Outline = std::vector<std::vector<PointF>>;  // closed, holes the other way around

struct Matrix {
    REAL m[6];
    Matrix(REAL a, REAL b, REAL c, REAL d, REAL x, REAL y) : m{a, b, c, d, x, y} {}
};

class GraphicsPath {
public:
    void AddString(const wchar_t* text, INT size, const FontFamily* family, INT style, REAL em, PointF at, const StringFormat*);
    void GetBounds(RectF* box) const;
    void Transform(const Matrix* by);
    Outline outline_;
};

class Brush {
public:
    virtual ~Brush() = default;
    virtual Color At(REAL x, REAL y) const = 0;
};
class SolidBrush final : public Brush {
public:
    explicit SolidBrush(Color color) : color_(color) {}
    Color At(REAL, REAL) const override { return color_; }

private:
    Color color_;
};
class LinearGradientBrush final : public Brush {
public:
    LinearGradientBrush(PointF from, PointF to, Color a, Color b) : from_(from), to_(to), colors_{a, b}, places_{0, 1} {}
    void SetWrapMode(int) {}
    void SetInterpolationColors(const Color* colors, const REAL* places, INT count) {
        colors_.assign(colors, colors + count);
        places_.assign(places, places + count);
    }
    Color At(REAL x, REAL y) const override;

private:
    PointF from_, to_;
    std::vector<Color> colors_;
    std::vector<REAL> places_;
};
class Pen {
public:
    Pen(Color color, REAL width) : own_(color), width_(width) {}
    Pen(const Brush* brush, REAL width) : brush_(brush), width_(width) {}
    void SetLineJoin(int) { round_ = true; }
    void SetStartCap(int) { round_ = true; }
    void SetEndCap(int) { round_ = true; }
    const Brush& Ink() const { return brush_ ? *brush_ : own_; }

    SolidBrush own_{Color()};
    const Brush* brush_ = nullptr;
    REAL width_;
    bool round_ = false;
};

struct BitmapData {
    UINT Width, Height;
    INT Stride, PixelFormat;
    void* Scan0;
    UINT_PTR Reserved;
};

class Bitmap {
public:
    Bitmap(INT w, INT h, int) : w_(w), h_(h), pixels_(size_t(w) * size_t(h)) {}
    UINT GetWidth() const { return UINT(w_); }
    int LockBits(const Rect*, UINT, int, BitmapData* data) const;  // a copy of it all
    int UnlockBits(BitmapData*) const { return 0; }

    INT w_, h_;
    std::vector<uint32_t> pixels_;  // ARGB, colours not multiplied
};

class Graphics {
public:
    explicit Graphics(Bitmap* to) : to_(*to) {}
    void SetSmoothingMode(int) {}
    void SetPixelOffsetMode(int) {}
    void ScaleTransform(REAL x, REAL y) { sx_ *= x, sy_ *= y; }
    void FillEllipse(const Brush* brush, REAL x, REAL y, REAL w, REAL h);
    void FillRectangle(const Brush* brush, REAL x, REAL y, REAL w, REAL h);
    void FillPolygon(const Brush* brush, const PointF* points, INT count);
    void FillPath(const Brush* brush, const GraphicsPath* path) { Fill(*brush, path->outline_); }
    void DrawArc(const Pen* pen, REAL x, REAL y, REAL w, REAL h, REAL start, REAL sweep);
    void DrawLine(const Pen* pen, PointF a, PointF b);
    void DrawLines(const Pen* pen, const PointF* points, INT count);
    void DrawPath(const Pen* pen, const GraphicsPath* path);

private:
    void Fill(const Brush& brush, const Outline& outline);

    Bitmap& to_;
    REAL sx_ = 1, sy_ = 1;
};

}  // namespace Gdiplus
