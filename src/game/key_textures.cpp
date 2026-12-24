#include "game/key_textures.h"

#include <algorithm>
#include <array>
#include <bit>
#include <string>
#include <vector>

#include "input/controls.h"
#include "input/keyboard.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "menu/key_cap.h"

using namespace kernel;

namespace {

struct Texture {
    uint32_t header = 0, data = 0;
    uint32_t w = 0, h = 0;
    std::string key;    // drawn on it
    uint32_t made = 0;  // for this version of the bindings
};

void Allocate(Texture& t, uint32_t w, uint32_t h) {
    constexpr uint32_t kArgb = 6, kTwoDimensions = 2 << 4, kColorBorder = 1 << 3, kOneLevel = 1 << 16;
    uint32_t bytes = w * h * 4;
    t.w = w, t.h = h;
    t.data = mem::AllocContiguous(bytes, 0, 0xFFFFFFFF, 0x1000);
    if (!t.data) return;
    mem::LeaveOut(bytes);
    t.header = mem::AllocSystem(20);
    W32(t.header, 0x00040001);  // a texture with one reference
    W32(t.header + 4, mem::PhysicalFromVirtual(t.data));
    W32(t.header + 8, 0);
    W32(t.header + 12, uint32_t(std::countr_zero(w)) << 20 | uint32_t(std::countr_zero(h)) << 24 | kOneLevel |
                           kArgb << 8 | kTwoDimensions | kColorBorder | 1);
    W32(t.header + 16, 0);
}

// The console keeps such a texture with the bits of x and y taking turns, until the shorter side runs out of them
uint32_t Place(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t at = 0;
    for (uint32_t bit = 1, out = 1; bit < std::max(w, h); bit <<= 1) {
        if (bit < w) at |= x & bit ? out : 0, out <<= 1;
        if (bit < h) at |= y & bit ? out : 0, out <<= 1;
    }
    return at;
}

void Write(const Texture& t, const std::vector<uint32_t>& pixels) {
    auto* to = static_cast<uint32_t*>(HostPtr(t.data));
    for (uint32_t y = 0; y < t.h; y++)
        for (uint32_t x = 0; x < t.w; x++) to[Place(x, y, t.w, t.h)] = pixels[y * t.w + x];
    gpu::MarkDirty(t.header);
}

// DXT1, without its transparent form, which these pictures use for their corners: those stay clear
std::vector<uint32_t> Unpack(const uint8_t* blocks, uint32_t w, uint32_t h) {
    std::vector<uint32_t> out(size_t(w) * h);
    for (uint32_t i = 0; i < w / 4 * (h / 4); i++, blocks += 8) {
        std::array<std::array<uint32_t, 3>, 4> colors;
        std::array<uint32_t, 2> ends{blocks[0] | uint32_t(blocks[1]) << 8, blocks[2] | uint32_t(blocks[3]) << 8};
        for (size_t e = 0; e < 2; e++)
            colors[e] = {(ends[e] >> 11) * 255 / 31, (ends[e] >> 5 & 63) * 255 / 63, (ends[e] & 31) * 255 / 31};
        bool clear = ends[0] <= ends[1];
        for (size_t c = 0; c < 3; c++) {
            colors[2][c] = clear ? (colors[0][c] + colors[1][c]) / 2 : (2 * colors[0][c] + colors[1][c]) / 3;
            colors[3][c] = clear ? 0 : (colors[0][c] + 2 * colors[1][c]) / 3;
        }
        for (uint32_t p = 0; p < 16; p++) {
            uint32_t pick = blocks[4 + p / 4] >> (p % 4 * 2) & 3;
            const auto& c = colors[pick];
            out[(i / (w / 4) * 4 + p / 4) * w + i % (w / 4) * 4 + p % 4] =
                (clear && pick == 3 ? 0 : 0xFF000000) | c[0] << 16 | c[1] << 8 | c[2];
        }
    }
    return out;
}

uint32_t Mix(uint32_t a, uint32_t b, float amount) {
    uint32_t out = 0;
    for (uint32_t shift = 0; shift < 32; shift += 8) {
        float from = float(a >> shift & 255), to = float(b >> shift & 255);
        out |= uint32_t(from + (to - from) * amount + 0.5f) << shift;
    }
    return out;
}

// where the boxes have the button and its name, in their own pixels. They are kept upside down
struct Box {
    uint64_t hash;
    int left, top, right, bottom;
};
constexpr Box kBoxes[] = {
    {0x59665DAA38DAAA5A, 60, 6, 104, 39},  // en
    {0xDF248A2CBAF83C7E, 60, 6, 104, 39},  // de
    {0xA0AFED99B76A3E5A, 60, 6, 104, 34},  // fr
    {0x5E5CD109B2DE6B65, 60, 6, 104, 39},  // es
    {0x50B77FA8A3A13A8D, 60, 6, 104, 39},  // it
};

const Box* FindBox(uint64_t hash) {
    auto found = std::find_if(std::begin(kBoxes), std::end(kBoxes), [&](const Box& b) { return b.hash == hash; });
    return found == std::end(kBoxes) ? nullptr : found;
}

}  // namespace

namespace key_textures {

uint32_t Cap(size_t control) {
    static std::array<Texture, controls::kCount> caps;
    Texture& t = caps[control];
    if (uint32_t now = keyboard::Version(); t.made != now) {
        t.made = now;
        t.key = keyboard::MainKey(control);
        constexpr uint32_t kSize = 64;
        if (!t.key.empty() && !t.data) Allocate(t, kSize, kSize);
        if (!t.key.empty() && t.data) Write(t, key_cap::Draw(t.key, kSize, kSize).pixels);
    }
    return t.key.empty() ? 0 : t.header;
}

bool IsMessageBox(uint64_t hash) { return FindBox(hash); }

uint32_t MessageBox(const gpu::TextureDesc& original, uint64_t hash) {
    constexpr size_t kBack = controls::Index("back");
    constexpr uint32_t kFiner = 2;  // than the original, for the key's name
    static Texture t;
    static uint64_t from = 0;
    const Box* box = FindBox(hash);
    if (uint32_t now = keyboard::Version(); box && (t.made != now || from != hash)) {
        t.made = now;
        from = hash;
        t.key = keyboard::MainKey(kBack);
        if (!t.data) Allocate(t, original.width * kFiner, original.height * kFiner);
        if (t.key.empty() || !t.data) return 0;
        std::vector<uint32_t> small =
            Unpack(static_cast<const uint8_t*>(HostPtr(original.data)), original.width, original.height);
        // the box's own colour from both sides over the button
        for (int y = box->top; y < box->bottom; y++) {
            uint32_t* row = &small[size_t(y) * original.width];
            for (int x = box->left; x < box->right; x++)
                row[x] = Mix(row[box->left - 1], row[box->right],
                             float(x - box->left + 1) / float(box->right - box->left + 1));
        }
        std::vector<uint32_t> pixels(size_t(t.w) * t.h);
        for (uint32_t y = 0; y < t.h; y++) {
            for (uint32_t x = 0; x < t.w; x++) {
                // between the original's pixels, or its letters would turn into steps
                float px = std::max(0.0f, (float(x) + 0.5f) / kFiner - 0.5f);
                float py = std::max(0.0f, (float(y) + 0.5f) / kFiner - 0.5f);
                auto x0 = uint32_t(px), y0 = uint32_t(py);
                uint32_t x1 = std::min(x0 + 1, original.width - 1), y1 = std::min(y0 + 1, original.height - 1);
                uint32_t above = Mix(small[y0 * original.width + x0], small[y0 * original.width + x1], px - float(x0));
                uint32_t below = Mix(small[y1 * original.width + x0], small[y1 * original.width + x1], px - float(x0));
                pixels[y * t.w + x] = Mix(above, below, py - float(y0));
            }
        }
        int h = (box->bottom - box->top - 5) * int(kFiner);
        int w = std::min(key_cap::WidthOf(t.key, h), 88 * int(kFiner));
        key_cap::Picture cap = key_cap::Draw(t.key, w, h);
        int left = (box->left + box->right) * int(kFiner) / 2 - w / 2,
            top = (box->top + box->bottom) * int(kFiner) / 2 - h / 2;
        left = std::min(left, int(t.w - 14 * kFiner) - w);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                uint32_t c = cap.pixels[size_t(h - 1 - y) * size_t(w) + size_t(x)];
                uint32_t& under = pixels[size_t(top + y) * t.w + size_t(left + x)];
                under = Mix(under, c | 0xFF000000, float(c >> 24) / 255);
            }
        }
        Write(t, pixels);
    }
    return t.key.empty() ? 0 : t.header;
}

}  // namespace key_textures
