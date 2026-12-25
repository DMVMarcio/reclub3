#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

#include "core/log.h"
#include "gpu/texturedumper.h"

// What a texture pack takes of memory: images kept in blocks, the ones no draw asks for let go, and smaller ones once
// the graphics card has no more room.
namespace gpu::pack_memory {

uint64_t Bytes(const texturedumper::Image& image);
uint64_t Budget();  // for the GPU copies of the pack's images: half the card's memory, or XBE_TEXTURE_MB

// a large image without compression into blocks, a quarter of its size or an eighth. Its sides are multiples of 4
void Compress(texturedumper::Image& image);

// without its largest levels, as many as it takes for it to fit beside `kept` bytes
void Fit(texturedumper::Image& image, uint64_t kept);

// Lets go of pack images unused for ten seconds, the oldest first, once most of the budget is taken. The textures that
// drew them look theirs up again when next drawn. Both maps hold the renderer's Tex.
template <class Textures, class Release>
void ReleaseIdle(Textures& packs, Textures& textures, uint64_t& kept, uint64_t present, Release release) {
    constexpr uint64_t kSweepEvery = 60, kIdle = 600;  // presents
    const uint64_t budget = Budget();
    if (present % kSweepEvery || kept < budget / 4 * 3) return;
    std::vector<typename Textures::iterator> idle;
    for (auto it = packs.begin(); it != packs.end(); ++it)
        if (it->second.frame + kIdle < present) idle.push_back(it);
    std::sort(idle.begin(), idle.end(), [](auto a, auto b) { return a->second.frame < b->second.frame; });
    size_t gone = 0;
    while (gone < idle.size() && kept > budget / 2) {
        auto& tex = idle[gone++]->second;
        kept -= std::min(kept, tex.bytes);
        tex.bytes = 0;
        tex.gone = true;
    }
    if (!gone) return;
    for (auto& [key, tex] : textures) {
        if (!tex.swap || !tex.swap->gone) continue;
        tex.swap = nullptr;
        tex.pack_gen = 0;
    }
    for (size_t i = 0; i < gone; i++) {
        release(idle[i]->second);
        packs.erase(idle[i]);
    }
    LOGI("texture pack: %zu images let go, %llu MB kept", gone, static_cast<unsigned long long>(kept >> 20));
}

}  // namespace gpu::pack_memory
