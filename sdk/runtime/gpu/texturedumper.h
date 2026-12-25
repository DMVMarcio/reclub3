#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>

#include <dxgiformat.h>

#include "gpu/texture.h"

// Texture packs and texture dumps. A console texture is named by a hash of its level 0 bytes, size and format; an
// image in textures\replacement\ beside the exe with that hash in its name is drawn in its place at any resolution,
// and textures\dumps\ gets each texture once as a PNG or DDS file to edit or upscale.
namespace gpu::texturedumper {

// rows tightly packed, block rows for the BC formats
struct Level {
    std::vector<uint8_t> px;
    uint32_t pitch = 0;
};

// level 0 first
struct Image {
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<Level> levels;
};

enum class Lookup { None, Loading, Ready };

// More folders of images, of packs the player installed: textures\replacement\ goes before them, and each before the
// next. From any thread
void SetPacks(std::vector<std::filesystem::path> folders);

// what a pack's picture stands for
struct Use {
    uint64_t key = 0;
    uint32_t after = 0;       // of two pictures in a pack for one texture, the one with the lower number is used
    bool half_alpha = false;  // 128 is opaque in it, as on the PS2
};
// by its name, .dds or .png, such as 256x256_0123456789abcdef_DXT1.png, or one the title knows; empty for any other
std::vector<Use> UsesOf(const std::filesystem::path& file);
// names of other makers' packs that the title can tell. Before any pack is listed; called on any thread
void SetNames(void (*names)(const std::filesystem::path& file, std::vector<Use>& uses));

// latches the texture settings, the render thread's, and lists the pack again once its files changed.
// true then: every pack image loads anew, GPU copies made before are stale
bool Update();
// changes with any texture setting: every texture's key and pack image are looked up again
uint32_t Generation();
// replacement on and the pack holds images
bool Replacing();

// the name of a texture's bytes, a P8 texture's with its 256 colours; 0 when neither the pack nor dumping applies
uint64_t Key(const TextureDesc& d, const FormatInfo& fi, const uint8_t* guest, const uint32_t* palette);

// once per key while dumping: PNG level 0, or DDS with every level in the format the renderer uploads
void Dump(uint64_t key, const TextureDesc& d, const uint8_t* guest, const uint32_t* palette);

// Ready moves the image into out; the first ask starts loading it off the calling thread.
// None: replacement off, no pack image for key, or its file did not load.
// kept: bytes the pack's images take already, a new one is made to fit. A frame is given only so many: Loading then
Lookup Take(uint64_t key, uint64_t kept, Image& out);

// Pictures the title makes itself in place of some textures, whatever the settings; an image of the pack goes before
// one. For the render thread. While the version stays, a picture is made once.
struct Maker {
    uint32_t largest;  // side of a texture it may want: larger ones are not even read
    uint32_t (*version)();
    bool (*wants)(uint64_t key, const TextureDesc& d);
    // in: the texture, as the renderer has it. None leaves it; Loading, for one made on another thread, asks again
    Lookup (*make)(uint64_t key, Image& image);
};
void SetMaker(const Maker& maker);  // before the renderer starts

}  // namespace gpu::texturedumper
