#include "game/picture_key.h"

#include <algorithm>
#include <map>
#include <utility>

#include "kernel/kernel.h"

namespace picture_key {

uint64_t Of(const gpu::State& state, uint32_t stage) {
    // The game loads others in the place of those left behind, so the first pixels tell them apart too
    static std::map<std::pair<uint32_t, uint64_t>, uint64_t> found;
    gpu::TextureDesc d;
    if (!gpu::DescribeStage(state, stage, d) || d.cube) return 0;
    const void* pixels = kernel::HostPtr(d.data);
    const uint32_t size = gpu::LevelSize(d, 0);
    const std::pair place{d.data, gpu::Hash(pixels, std::min(size, 256u))};
    if (auto at = found.find(place); at != found.end()) return at->second;
    if (found.size() > 4096) found.clear();
    const uint32_t shape[] = {d.format, d.width, d.height};
    return found[place] = gpu::Hash(pixels, size, gpu::Hash(shape, sizeof(shape)));
}

}  // namespace picture_key
