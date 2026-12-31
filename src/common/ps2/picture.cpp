#include "common/ps2/picture.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace ps2 {
namespace {

// The PS2's texture object. Its class has another number in each version of the tools that made the cars, all of them
// in the same stretch.
constexpr uint32_t kSize = 0x88;
constexpr uint16_t kClasses = 0x007A;  // the upper half
constexpr uint32_t kOwn = 0x04;        // whether it has the pixels, or only the name of one that does
constexpr uint16_t kIsOwn = 0xCD00;
// A texture of a movie: TEX0, its palette's object, who keeps its pixels. Of the latter: the pixels, how they are sent.
constexpr uint32_t kMovieTex0 = 0x40, kMoviePalette = 0x90, kPaletteSkip = 0x10, kMovieKeeper = 0x94;
constexpr uint32_t kKeeperPixels = 0x08, kKeeperOrder = 0x30, kKeptAs32Bit = 1;
constexpr uint32_t kUse = 0x09, kComposed = 0x4C;
constexpr uint32_t kTex0 = 0x10;  // the graphics chip's TEX0 register: format, size, palette's format
constexpr uint32_t kData = 0x48;  // a pointer for each level, twelve bytes apart: its pixels come 0x90 after it
constexpr uint32_t kDataStep = 12, kDataSkip = 0x90;
constexpr uint32_t kName = 0x78;      // pointer
constexpr uint32_t kQuads = 0x80;     // the size in 16 bytes of the last level, which the palette follows
constexpr uint32_t kShuffled = 0x84;  // whether they are in the chip's order
constexpr uint32_t kLevels = 0x86, kMostLevels = 4;
// The formats of TEX0
constexpr uint32_t kIndexed8 = 0x13, kIndexed4 = 0x14;

// The Xbox's
constexpr uint32_t kXboxClass = 0x005DCDAC, kXboxPagedClass = 0x005DDE34;  // the game writes its own over them
constexpr uint32_t kXboxSize = 0x80, kXboxName = 0x70;
// What it draws from: a block of the memory of the tool that made the file, that one's notes about it, Direct3D's
// header, and the pixels.
constexpr uint32_t kBlockHeader = 0x20, kBlockPixels = 0x80;
constexpr uint32_t kTool = 0x0073C2C0, kKeptApart = 0xFFFF0010;  // as in every file
constexpr uint32_t kMostSide = 1024;

uint32_t Colour(const uint8_t* rgba) {
    const uint32_t alpha = std::min(rgba[3] * 255u / 128u, 255u);
    return alpha << 24 | uint32_t(rgba[0]) << 16 | uint32_t(rgba[1]) << 8 | rgba[2];
}

// Where the chip keeps the 8-bit pixel (x, y) of a picture sent to it as a 32-bit one of half the sides.
uint32_t Shuffled8(uint32_t x, uint32_t y, uint32_t width) {
    const uint32_t block = (y & ~15u) * width + (x & ~15u) * 2;
    const uint32_t swap = (((y + 2) >> 2) & 1) * 4, row = (((y & ~3u) >> 1) + (y & 1)) & 7;
    return block + row * width * 2 + ((x + swap) & 7) * 4 + ((y >> 1) & 1) + ((x >> 2) & 2);
}

// What a texture object tells about its pixels.
struct Shape {
    uint32_t width = 0, height = 0, bits = 0, levels = 0;
    bool shuffled = false;

    uint32_t Bytes(uint32_t level) const { return (width * height * bits / 8) >> (level * 2); }
    uint32_t Palette() const { return 4u << bits; }
};
Shape ShapeOf(const Image& image, uint32_t at) {
    const uint64_t tex0 = image.Get<uint64_t>(at + kTex0);
    const uint32_t format = uint32_t(tex0 >> 20) & 0x3F;
    Shape out{1u << (uint32_t(tex0 >> 26) & 15), 1u << (uint32_t(tex0 >> 30) & 15)};
    out.bits = format == kIndexed8 ? 8 : 4;
    out.levels = image.Get<uint8_t>(at + kLevels);
    out.shuffled = image.Get<uint8_t>(at + kShuffled) != 0;
    if ((format != kIndexed8 && format != kIndexed4) || !out.levels || out.levels > kMostLevels ||
        out.width > kMostSide || out.height > kMostSide ||
        out.Bytes(out.levels - 1) != image.Get<uint16_t>(at + kQuads) * 16u)
        throw Broken("a texture of no known kind");
    if (out.shuffled && (out.bits == 4 || out.width < 16 || out.height < 16))
        throw Broken("a texture in no known order");
    return out;
}

// The same of one of 16 colours, 128x128: which half byte. The chip is given it as 64x32 pixels of 32 bits.
constexpr uint32_t kShuffled4Side = 128;
uint32_t Shuffled4(uint32_t x, uint32_t y) {
    const uint32_t row = y % 4, column = y / 4 % 4, half = row / 2;
    const uint32_t turned = (half ^ (column & 1)) ? x ^ 4 : x;
    return x / 32 * 4096 + column * 1024 + (row & 1) * 512 + y / 16 * 64 + turned % 8 * 8 + x / 8 % 4 * 2 + half;
}

Indexed Read(const Shape& shape, const uint8_t* data, const uint8_t* palette) {
    Indexed out{shape.width, shape.height, std::vector<uint8_t>(size_t(shape.width) * shape.height), {}};
    for (uint32_t y = 0; y < out.height; ++y)
        for (uint32_t x = 0; x < out.width; ++x) {
            const uint32_t i = y * out.width + x;
            const uint32_t from = !shape.shuffled ? i : shape.bits == 4 ? Shuffled4(x, y) : Shuffled8(x, y, out.width);
            uint32_t index = shape.bits == 4 ? (data[from / 2] >> (from % 2 * 4)) & 15u : data[from];
            // the second and the third row of eight colours of every 32 change places
            if (shape.bits == 8) index = (index & ~0x18u) | (index & 8u) << 1 | (index & 16u) >> 1;
            out.indices[i] = uint8_t(index);
        }
    for (uint32_t i = 0; i < shape.Palette(); i += 4) out.palette.push_back(Colour(palette + i));
    return out;
}

uint32_t Pixels(const Image& image, uint32_t at, uint32_t level) {
    return image.Follow(at + kData + level * kDataStep) + kDataSkip;
}

}  // namespace

uint32_t Swizzled(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    uint32_t out = 0;
    for (uint32_t bit = 1, to = 1; bit < width || bit < height; bit <<= 1) {
        if (bit < width) {
            if (x & bit) out |= to;
            to <<= 1;
        }
        if (bit < height) {
            if (y & bit) out |= to;
            to <<= 1;
        }
    }
    return out;
}

bool IsTexture(const Image& image, uint32_t at) {
    if (at + kSize > image.Size() || image.Get<uint16_t>(at + 2) != kClasses) return false;
    if (image.Get<uint16_t>(at + kOwn) != kIsOwn) return false;
    if (!image.Points(image.Get(at + kData)) || !image.Points(image.Get(at + kName))) return false;
    const uint32_t format = uint32_t(image.Get<uint64_t>(at + kTex0) >> 20) & 0x3F;
    return format == kIndexed8 || format == kIndexed4;
}

Picture Indexed::Coloured() const {
    Picture out{width, height, std::vector<uint32_t>(indices.size())};
    for (size_t i = 0; i < indices.size(); ++i) out.pixels[i] = palette[indices[i]];
    return out;
}

Picture ReadTexture(const Image& image, uint32_t at) {
    const Shape shape = ShapeOf(image, at);
    const uint8_t* data = image.At(Pixels(image, at, 0), shape.Bytes(0));
    const uint8_t* palette =
        image.At(Pixels(image, at, shape.levels - 1) + shape.Bytes(shape.levels - 1), shape.Palette());
    return Read(shape, data, palette).Coloured();
}

MovieTexture ReadMovieTexture(const Image& image, uint32_t at) {
    const uint64_t tex0 = image.Get<uint64_t>(at + kMovieTex0);
    const uint32_t format = uint32_t(tex0 >> 20) & 0x3F, keeper = image.Follow(at + kMovieKeeper);
    Shape shape{1u << (uint32_t(tex0 >> 26) & 15), 1u << (uint32_t(tex0 >> 30) & 15)};
    shape.bits = format == kIndexed8 ? 8 : 4;
    shape.levels = 1;
    shape.shuffled = image.Get<uint8_t>(keeper + kKeeperOrder) == kKeptAs32Bit;
    if ((format != kIndexed8 && format != kIndexed4) || shape.width > kMostSide || shape.height > kMostSide ||
        (shape.shuffled && (shape.bits == 8 ? shape.width < 16 || shape.height < 16
                                            : shape.width != kShuffled4Side || shape.height != kShuffled4Side)))
        throw Broken("a texture of no known kind");
    MovieTexture out{{},
                     image.Follow(keeper + kKeeperPixels),
                     shape.Bytes(0),
                     image.Follow(at + kMoviePalette) + kPaletteSkip,
                     shape.Palette()};
    out.picture = Read(shape, image.At(out.pixels, out.pixel_bytes), image.At(out.palette, out.palette_bytes));
    return out;
}

bool IsPagedTexture(const Image& image, uint32_t at) {
    if (at + kSize > image.Size() || image.Get<uint16_t>(at + 2) != kClasses) return false;
    if (image.Get<uint8_t>(at + kOwn) || image.Get(at + kData)) return false;
    const uint32_t format = uint32_t(image.Get<uint64_t>(at + kTex0) >> 20) & 0x3F;
    return (format == kIndexed8 || format == kIndexed4) && image.Points(image.Get(at + kName));
}

Place PlaceOf(const Image& image, uint32_t at, uint32_t level) {
    const uint32_t entry = at + kData + level * kDataStep;
    return {image.Get(entry + 4), image.Get(entry + 8)};
}

uint32_t LevelsOf(const Image& image, uint32_t at) { return ShapeOf(image, at).levels; }

Indexed ReadPagedTexture(const Image& image, uint32_t at, std::span<const uint8_t> first,
                         std::span<const uint8_t> last) {
    // those the game itself draws others with are in plain order, with red and blue swapped
    const bool composed = image.Get<uint8_t>(at + kUse) == kComposed;
    Shape shape = ShapeOf(image, at);
    if (composed) shape.shuffled = false;
    const uint32_t palette = kDataSkip + shape.Bytes(shape.levels - 1);
    if (kDataSkip + shape.Bytes(0) > first.size() || palette + shape.Palette() > last.size())
        throw Broken("a texture larger than its place");
    Indexed out = Read(shape, first.data() + kDataSkip, last.data() + palette);
    if (composed)
        for (uint32_t& colour : out.palette)
            colour = (colour & 0xFF00FF00) | (colour & 0xFF) << 16 | (colour >> 16 & 0xFF);
    return out;
}

void ConvertPagedTexture(Image& image, uint32_t at, uint32_t width, uint32_t height, Place place) {
    const uint32_t name = image.Follow(at + kName);
    std::memset(image.At(at, kXboxSize) + 8, 0, kXboxSize - 8);
    image.Set(at, kXboxPagedClass);
    image.Set(at + 0x08, uint16_t(width));
    image.Set(at + 0x0A, uint16_t(height));
    image.Set(at + 0x10, place);
    image.Set(at + 0x68, 0x01000001u);
    image.SetPointer(at + kXboxName, name);
}

void ConvertTexture(Image& image, uint32_t at) {
    const Picture picture = ReadTexture(image, at);
    const uint32_t name = image.Follow(at + kName);
    const Shape shape = ShapeOf(image, at);
    for (uint32_t i = 0; i < shape.levels; ++i) image.Free(Pixels(image, at, i), shape.Bytes(i));
    const uint32_t bytes = uint32_t(picture.pixels.size()) * 4;
    const uint32_t block = image.Add(kBlockPixels, 128), data = image.AddPlain(bytes, 128);
    const uint32_t header = block + kBlockHeader;

    std::memset(image.At(at, kXboxSize) + 8, 0, kXboxSize - 8);  // the kind and its users stay
    image.Set(at, kXboxClass);
    image.Set(at + 0x08, uint16_t(picture.width));
    image.Set(at + 0x0A, uint16_t(picture.height));
    image.SetPointer(at + 0x0C, block);
    image.Set(at + 0x68, 0x01000001u);
    image.SetPointer(at + kXboxName, name);

    image.Set(block + 0x04, kTool);
    image.SetPointer(block + 0x08, at + 0x0C);
    image.Set(block + 0x0C, bytes + 0x100);
    image.Set(block + 0x14, kKeptApart);
    // Direct3D's: a texture, used once; where; no lock; two dimensions, 32-bit in its own order, one level, the sides
    image.Set(header, 0x00040001u);
    image.Set(header + 0x04, (image.Base() + data) & 0x0FFFFFFFu);
    image.Set(header + 0x0C, 0x00010629u | uint32_t(std::countr_zero(picture.width)) << 20 |
                                 uint32_t(std::countr_zero(picture.height)) << 24);
    for (uint32_t y = 0; y < picture.height; ++y)
        for (uint32_t x = 0; x < picture.width; ++x)
            image.Set(data + Swizzled(x, y, picture.width, picture.height) * 4, picture.pixels[y * picture.width + x]);
}

}  // namespace ps2
