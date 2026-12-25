#include "game/key_textures.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "game/guest_texture.h"
#include "input/active_device.h"
#include "input/controls.h"
#include "input/keyboard.h"
#include "input/pad_signs.h"
#include "kernel/kernel.h"
#include "menu/key_cap.h"
#include "menu/pad_button.h"

using namespace kernel;

namespace {

struct Texture {
    guest_texture::Texture on;
    std::string key;    // drawn on it
    uint32_t made = 0;  // for this look
};

constexpr uint32_t kCapSize = 64;
std::array<Texture, controls::kCount> g_caps;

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

// what the pictures show: the keys of this version of the bindings, or one of the controller's
uint32_t Look() {
    constexpr uint32_t kButtons = 1u << 31;
    return active_device::Keyboard() ? keyboard::Version() : kButtons | uint32_t(pad_signs::Shown());
}

}  // namespace

namespace key_textures {

void Reserve(std::span<const size_t> shown) {
    for (size_t control : shown) guest_texture::Fit(g_caps[control].on, kCapSize, kCapSize);
}

uint32_t Cap(size_t control) {
    Texture& t = g_caps[control];
    if (uint32_t now = Look(); t.made != now) {
        t.made = now;
        const bool keys = active_device::Keyboard();
        const std::string button = controls::kAll[control].id;
        t.key = keys ? keyboard::MainKey(control) : button;
        if (!t.key.empty() && guest_texture::Fit(t.on, kCapSize, kCapSize))
            guest_texture::Write(t.on, keys ? key_cap::Draw(t.key, kCapSize, kCapSize).pixels
                                            : pad_button::Draw(button, kCapSize).pixels);
    }
    return t.key.empty() ? 0 : t.on.header;
}

bool IsMessageBox(uint64_t hash) { return FindBox(hash); }

uint32_t MessageBox(const gpu::TextureDesc& original, uint64_t hash) {
    constexpr size_t kBack = controls::Index("back");
    constexpr uint32_t kFiner = 2;  // than the original, for the key's name
    static Texture t;
    static uint64_t from = 0;
    const Box* box = FindBox(hash);
    if (uint32_t now = Look(); box && (t.made != now || from != hash)) {
        t.made = now;
        from = hash;
        const bool keys = active_device::Keyboard();
        t.key = keys ? keyboard::MainKey(kBack) : pad_signs::BackWord();
        if (!guest_texture::Fit(t.on, original.width * kFiner, original.height * kFiner) || t.key.empty()) return 0;
        const uint32_t wide = t.on.w, high = t.on.h;
        std::vector<uint32_t> small =
            Unpack(static_cast<const uint8_t*>(HostPtr(original.data)), original.width, original.height);
        // the box's own colour from both sides over the button
        for (int y = box->top; y < box->bottom; y++) {
            uint32_t* row = &small[size_t(y) * original.width];
            for (int x = box->left; x < box->right; x++)
                row[x] = Mix(row[box->left - 1], row[box->right],
                             float(x - box->left + 1) / float(box->right - box->left + 1));
        }
        std::vector<uint32_t> pixels(size_t(wide) * high);
        for (uint32_t y = 0; y < high; y++) {
            for (uint32_t x = 0; x < wide; x++) {
                // between the original's pixels, or its letters would turn into steps
                float px = std::max(0.0f, (float(x) + 0.5f) / kFiner - 0.5f);
                float py = std::max(0.0f, (float(y) + 0.5f) / kFiner - 0.5f);
                auto x0 = uint32_t(px), y0 = uint32_t(py);
                uint32_t x1 = std::min(x0 + 1, original.width - 1), y1 = std::min(y0 + 1, original.height - 1);
                uint32_t above = Mix(small[y0 * original.width + x0], small[y0 * original.width + x1], px - float(x0));
                uint32_t below = Mix(small[y1 * original.width + x0], small[y1 * original.width + x1], px - float(x0));
                pixels[y * wide + x] = Mix(above, below, py - float(y0));
            }
        }
        int h = (box->bottom - box->top - 5) * int(kFiner);
        int w = std::min(keys ? key_cap::WidthOf(t.key, h) : pad_button::WidthOf(t.key, h), 88 * int(kFiner));
        key_cap::Picture cap = keys ? key_cap::Draw(t.key, w, h) : pad_button::Plate(t.key, w, h);
        int left = (box->left + box->right) * int(kFiner) / 2 - w / 2,
            top = (box->top + box->bottom) * int(kFiner) / 2 - h / 2;
        left = std::min(left, int(wide - 14 * kFiner) - w);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                uint32_t c = cap.pixels[size_t(h - 1 - y) * size_t(w) + size_t(x)];
                uint32_t& under = pixels[size_t(top + y) * wide + size_t(left + x)];
                under = Mix(under, c | 0xFF000000, float(c >> 24) / 255);
            }
        }
        guest_texture::Write(t.on, pixels);
    }
    return t.key.empty() ? 0 : t.on.header;
}

}  // namespace key_textures
