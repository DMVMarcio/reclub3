#pragma once
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <vector>

namespace rays {

// parts of one buffer, given out and taken back; a part taken back is given again once no frame can be reading it
class Pool {
public:
    void Clear(uint64_t bytes) {
        free_ = {{0, bytes}};
        waiting_.clear();
    }
    // sizes are a multiple of what the parts must start at
    std::optional<uint64_t> Take(uint64_t bytes) {
        for (auto it = free_.begin(); it != free_.end(); ++it) {
            auto [at, room] = *it;
            if (room < bytes) continue;
            free_.erase(it);
            if (room > bytes) free_[at + bytes] = room - bytes;
            return at;
        }
        return std::nullopt;
    }
    void Give(uint64_t at, uint64_t bytes, uint64_t frame) { waiting_.push_back({frame, at, bytes}); }
    void Collect(uint64_t oldest_read) {
        std::erase_if(waiting_, [&](const Part& p) {
            if (p.frame >= oldest_read) return false;
            Join(p.at, p.bytes);
            return true;
        });
    }

private:
    struct Part {
        uint64_t frame, at, bytes;
    };
    void Join(uint64_t at, uint64_t bytes) {
        auto it = free_.emplace(at, bytes).first;
        if (auto next = std::next(it); next != free_.end() && at + bytes == next->first) {
            it->second += next->second;
            free_.erase(next);
        }
        if (it == free_.begin()) return;
        auto before = std::prev(it);
        if (before->first + before->second != at) return;
        before->second += it->second;
        free_.erase(it);
    }
    std::map<uint64_t, uint64_t> free_;  // start to size
    std::vector<Part> waiting_;
};

}  // namespace rays
