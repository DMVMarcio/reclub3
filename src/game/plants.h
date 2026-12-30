#pragma once
#include <cstdint>
#include <vector>

#include "game/scene.h"
#include "gpu/state.h"
#include "gpu/vertex.h"

// Which draws are plants. The game has some thirty textures of them, each a picture of leaves with a strip of bark, or
// of a pot, beside it; a draw holds the trunk and a few flat cards of leaves. Render thread.
namespace plants {

enum class Leaf : uint8_t { Broad, Narrow, Needle, Frond };  // Frond: of palms, whose cards have the shape already

// the texture, as leaves are to be drawn after it
struct Species {
    Leaf leaf = Leaf::Broad;
    float size = 1;  // of a spray of leaves, against others on as large a crown
    // the part of the picture that is bark or a pot, all of it opaque; none when empty
    float bark[4] = {};              // left, top, right, bottom
    std::vector<uint32_t> pigments;  // some of its leaves' colours, blue in the low byte
    // whether a place in the picture, which repeats, has a leaf
    std::vector<uint8_t> leaves;
    uint32_t width = 0, height = 0;

    bool Bark(float u, float v) const;
    bool Leafy(float u, float v) const;
};

const Species* Of(const gpu::State& state);  // null when the draw is no plant
void Reset();

}  // namespace plants
