#pragma once
#include <cstdint>
#include <vector>

#include "common/ps2/blocks.h"
#include "common/ps2/picture.h"

// The pictures of the Xbox's own menus. Most of those in a changed menu of the PS2 version are the same: taken from
// here they are as sharp as on the disc, and what knows the disc's pictures (HD icons, texture packs) knows them.
namespace ps2 {

class DiscPictures {
public:
    void Add(const std::vector<uint8_t>& movie);       // a file flash/<name>.xbck; one that is none adds nothing
    const Packed* Find(const Picture& picture) const;  // null when there is none like it

private:
    struct Entry {
        Packed packed;
        Picture picture;
    };
    std::vector<Entry> all_;
};

}  // namespace ps2
