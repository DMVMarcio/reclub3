#include "common/ps2/movie.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <span>
#include <unordered_set>

#include "common/ps2/blocks.h"
#include "common/ps2/image.h"
#include "common/ps2/picture.h"

// Both consoles have the same objects, each as large on both; the two compilers put an object's class in other places,
// and the pictures are each console's own. So all objects are visited, from the root on, and changed where they are.
// Found by comparing the 755 movies that both discs have.
namespace ps2 {
namespace {

constexpr uint32_t kVersion = 6;  // on both
constexpr uint32_t kMost = 1u << 20;

// ---- The root is a clip too, with the movie's symbols.
constexpr uint32_t kFrameCount = 0x08, kFrames = 0x0C, kFrameSize = 8, kFrameCommands = 4;
constexpr uint32_t kSymbols = 0x10, kSymbolCount = 0x2A;
constexpr uint32_t kRootEnd = 0x30, kXboxRootEnd = 0x2C;  // the same number

// ---- What a frame does, a list
constexpr uint32_t kNext = 0x04;
enum Command : uint8_t { kPlace, kPlaceClip, kRemove, kAct };
constexpr uint32_t kPlaceMatrix = 0x10, kPlaceColours = 0x14;
constexpr uint32_t kClipEvents = 0x20, kClipEventCount = 0x1C, kClipName = 0x24;
constexpr uint32_t kEventSize = 12, kEventActions = 4;
constexpr uint32_t kActions = 0x0C;

// ---- The symbols
enum Symbol : uint8_t { kShape = 1, kClip, kButton, kBitmap, kFont, kText, kField };
constexpr uint32_t kFills = 0x08, kLines = 0x0C, kStrips = 0x10, kFillCount = 0x14, kLineCount = 0x16;
constexpr uint32_t kFillSize = 0x28, kFillColour = 0x04, kFillBitmap = 0x20, kFillGradient = 0x24;
constexpr uint32_t kLineSize = 8, kLineColour = 4;
constexpr uint32_t kGradientCount = 0x18, kGradientPlaces = 0x1C, kGradientColours = 0x20;
constexpr uint32_t kButtonParts = 0x0C, kButtonPartCount = 0x09, kButtonPartSize = 0x28, kButtonPartSymbol = 0x24;
constexpr uint32_t kButtonEvents = 0x10, kButtonEventCount = 0x0A, kButtonEventSize = 8;
constexpr uint32_t kBitmapTexture = 0x08;
constexpr uint32_t kFontTables[] = {0x0C, 0x10, 0x14}, kFontSizes = 0xA0, kFontSizeCount = 0x98;
constexpr uint32_t kSizeTextures = 0x00, kSizeBoxes = 0x04, kSizePages = 0x0C, kSizeTextureCount = 0x10;
constexpr uint32_t kTextLetters = 0x20;
constexpr uint32_t kFieldText = 0x08, kFieldName = 0x0C, kFieldColour = 0x14;

// ---- A texture, its sides in 16 bits each, and who keeps its pixels; all of those are a list
constexpr uint32_t kTextureSize = 0xA0, kTextureSides = 0x88, kTextureKeeper = 0x94;
constexpr uint32_t kKeeperNext = 0x04, kKeeperPixels = 0x08;
constexpr uint32_t kXboxTextureSize = 0x20, kXboxHeaderSize = 0x20, kPaletteObjectSize = 0x40;
constexpr uint16_t kPage = 5, kWhole = 0x0A, kClear = 0x10;  // what the Xbox's keeper has: a palette, DXT1, DXT5

class Movie {
public:
    Movie(const std::vector<uint8_t>& file, const DiscPictures& disc) : disc_(disc), image_(file) {
        if (image_.Version() != kVersion) throw Broken("no movie of the PS2 version");
        Swap(0);
        image_.Set(kXboxRootEnd, image_.Get(kRootEnd));
        const uint32_t frames = Frames(0);
        for (uint32_t i = 0; i < image_.Get<uint16_t>(kFrameCount); ++i) SwapColour(frames + i * kFrameSize);
        const uint32_t symbols = Pointer(kSymbols);
        for (uint32_t i = 0; i < image_.Get<uint16_t>(kSymbolCount); ++i)
            if (const uint32_t at = Pointer(symbols + i * 4)) VisitSymbol(at);
    }

    std::vector<uint8_t> File() { return image_.File(kVersion); }

private:
    // Where the pointer at `at` leads; 0 for none, as nothing points to the root. What a fill of another kind has there
    // is any number.
    uint32_t Pointer(uint32_t at) {
        if (!image_.Points(image_.Get(at))) return 0;
        image_.Known(at);
        return image_.Follow(at);
    }
    bool First(uint32_t at) { return seen_.insert(at).second; }

    // The class goes before the kind.
    void Swap(uint32_t at) {
        const uint32_t kind = image_.Get(at);
        image_.Set(at, image_.Get(at + 4));
        image_.Set(at + 4, kind);
    }
    // red and blue
    void SwapColour(uint32_t at) {
        const uint32_t colour = image_.Get(at);
        image_.Set(at, (colour & 0xFF00FF00) | (colour & 0xFF) << 16 | (colour >> 16 & 0xFF));
    }

    uint32_t Frames(uint32_t clip) {
        const uint32_t frames = Pointer(clip + kFrames);
        if (frames)
            for (uint32_t i = 0; i < image_.Get<uint16_t>(clip + kFrameCount); ++i)
                for (uint32_t at = Pointer(frames + i * kFrameSize + kFrameCommands); at && First(at);)
                    at = VisitCommand(at);
        return frames;
    }

    // Gives the next one.
    uint32_t VisitCommand(uint32_t at) {
        const uint8_t kind = image_.Get<uint8_t>(at);
        const uint32_t next = image_.Get(at + kNext) ? image_.Follow(at + kNext) : 0;
        if (kind == kPlace || kind == kPlaceClip) {
            Pointer(at + kPlaceMatrix);
            Pointer(at + kPlaceColours);
        } else if (kind == kAct) {
            Pointer(at + kActions);
        } else if (kind != kRemove) {
            throw Broken("a frame does what no other movie does");
        }
        if (kind == kPlaceClip) {
            Pointer(at + kClipName);
            if (const uint32_t events = Pointer(at + kClipEvents))
                for (uint32_t i = 0; i < Count(image_.Get(at + kClipEventCount)); ++i)
                    Pointer(events + i * kEventSize + kEventActions);
        }
        // kind, next, class to class, kind, next
        const uint32_t first = image_.Get(at), second = image_.Get(at + 4);
        image_.Set(at, image_.Get(at + 8));
        image_.Set(at + 4, first);
        image_.Set(at + 8, second);
        if (next) image_.Known(at + 8);
        return next;
    }

    static uint32_t Count(uint32_t count) {
        if (count > kMost) throw Broken("too many of something");
        return count;
    }

    void VisitSymbol(uint32_t at) {
        if (!First(at)) return;
        switch (image_.Get<uint8_t>(at)) {
            case kShape:
                VisitShape(at);
                break;
            case kClip:
                Frames(at);
                break;
            case kButton:
                VisitButton(at);
                break;
            case kBitmap:
                VisitTexture(Pointer(at + kBitmapTexture));
                break;
            case kFont:
                VisitFont(at);
                break;
            case kText:
                Pointer(at + kTextLetters);
                break;
            case kField:
                Pointer(at + kFieldText);
                Pointer(at + kFieldName);
                SwapColour(at + kFieldColour);
                break;
            default:
                throw Broken("a symbol of no known kind");
        }
        Swap(at);
    }

    void VisitShape(uint32_t at) {
        const uint32_t fills = Pointer(at + kFills);
        const uint32_t lines = Pointer(at + kLines);
        Pointer(at + kStrips);
        for (uint32_t i = 0; lines && i < image_.Get<uint16_t>(at + kLineCount); ++i)
            SwapColour(lines + i * kLineSize + kLineColour);
        for (uint32_t i = 0; fills && i < image_.Get<uint16_t>(at + kFillCount); ++i) {
            const uint32_t fill = fills + i * kFillSize;
            SwapColour(fill + kFillColour);
            Pointer(fill + kFillBitmap);
            if (const uint32_t gradient = Pointer(fill + kFillGradient); gradient && First(gradient)) {
                Pointer(gradient + kGradientPlaces);
                const uint32_t colours = Pointer(gradient + kGradientColours);
                for (uint32_t j = 0; colours && j < image_.Get<uint16_t>(gradient + kGradientCount); ++j)
                    SwapColour(colours + j * 4);
            }
        }
    }

    void VisitButton(uint32_t at) {
        const uint32_t parts = Pointer(at + kButtonParts), events = Pointer(at + kButtonEvents);
        for (uint32_t i = 0; parts && i < image_.Get<uint8_t>(at + kButtonPartCount); ++i)
            Pointer(parts + i * kButtonPartSize + kButtonPartSymbol);
        for (uint32_t i = 0; events && i < image_.Get<uint8_t>(at + kButtonEventCount); ++i)
            Pointer(events + i * kButtonEventSize + 4);
    }

    void VisitFont(uint32_t at) {
        for (const uint32_t table : kFontTables) Pointer(at + table);
        for (uint32_t i = 0; i < image_.Get<uint16_t>(at + kFontSizeCount); ++i) {
            const uint32_t size = Pointer(at + kFontSizes + i * 4);
            if (!size || !First(size)) continue;
            const uint32_t textures = Pointer(size + kSizeTextures);
            Pointer(size + kSizeBoxes);
            Pointer(size + kSizePages);
            for (uint32_t j = 0; textures && j < Count(image_.Get(size + kSizeTextureCount)); ++j)
                VisitTexture(Pointer(textures + j * 4), true);
        }
    }

    // `page`: of a font. The Xbox's have a palette, by which others know them (game/font_pages.cpp).
    void VisitTexture(uint32_t at, bool page = false) {
        if (!at || !First(at)) return;
        const MovieTexture old = ReadMovieTexture(image_, at);
        const uint32_t sides = image_.Get(at + kTextureSides), keeper = image_.Follow(at + kTextureKeeper);
        if (!First(keeper)) throw Broken("two textures of the same pixels");
        image_.Free(old.pixels, old.pixel_bytes);
        image_.Free(old.palette, old.palette_bytes);
        image_.Free(at + kXboxTextureSize, kTextureSize - kXboxTextureSize);

        std::memset(image_.At(at, kXboxTextureSize), 0, kXboxTextureSize);
        image_.Set(at + 0x08, sides);
        image_.Set(at + 0x0C, page ? 0x00060000u : 0x00040000u);
        if (page) Lead(at + 0x10, AddPalette(old.picture));
        Lead(at + 0x14, keeper);
        image_.Set(at + 0x18, 1u);

        Pointer(keeper + kKeeperNext);
        uint16_t kind = kPage;
        if (page) {
            Lead(keeper + kKeeperPixels, AddPage(old.picture));
        } else {
            const Picture picture = old.picture.Coloured();
            const Packed* same = disc_.Find(picture);
            const Packed packed = same ? *same : Pack(picture);
            Lead(keeper + kKeeperPixels, AddPixels(packed.format, packed.blocks));
            kind = packed.clear ? kClear : kWhole;
        }
        image_.Set(keeper + 0x0C, kind);
        image_.Set(keeper + 0x0E, uint16_t(sides));
        image_.Set(keeper + 0x10, sides >> 16);
    }

    // Direct3D's header of a texture, used once, with its pixels
    uint32_t AddPixels(uint32_t format, std::span<const uint8_t> pixels) {
        const uint32_t size = uint32_t(pixels.size()), header = image_.Add(kXboxHeaderSize);
        const uint32_t data = image_.AddPlain(size, 128);
        std::memcpy(image_.At(data, size), pixels.data(), size);
        image_.Set(header, 0x00040001u);
        Lead(header + 0x04, data);
        image_.Set(header + 0x0C, format);
        return header;
    }
    uint32_t AddPage(const Indexed& picture) {
        std::vector<uint8_t> pixels(picture.indices.size());
        for (uint32_t y = 0; y < picture.height; ++y)
            for (uint32_t x = 0; x < picture.width; ++x)
                pixels[Swizzled(x, y, picture.width, picture.height)] = picture.indices[y * picture.width + x];
        return AddPixels(0x00010B29u | uint32_t(std::countr_zero(picture.width)) << 20 |
                             uint32_t(std::countr_zero(picture.height)) << 24,
                         pixels);
    }
    uint32_t AddPalette(const Indexed& picture) {
        const uint32_t object = image_.Add(kPaletteObjectSize), size = 256 * 4;
        const uint32_t colours = image_.AddPlain(size, 128);
        std::memcpy(image_.At(colours, size), picture.palette.data(),
                    std::min<size_t>(size, picture.palette.size() * 4));
        image_.Set(object, 0x01000001u);
        image_.Set(object + 0x04, 0x00030001u);  // Direct3D's: a palette, used once
        Lead(object + 0x08, colours);
        Lead(object + 0x10, colours);
        return object;
    }

    void Lead(uint32_t at, uint32_t to) {
        image_.SetPointer(at, to);
        image_.Known(at);
    }

    const DiscPictures& disc_;
    Image image_;
    std::unordered_set<uint32_t> seen_;
};

}  // namespace

std::vector<uint8_t> ConvertMovie(const std::vector<uint8_t>& file, const DiscPictures& disc) {
    return Movie(file, disc).File();
}

}  // namespace ps2
