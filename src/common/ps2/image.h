#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

// A resource of the game as both consoles keep it: a header of 0x80 bytes, then a picture of memory whose pointers are
// addresses from `base` on. Whatever leaves the picture throws, for the files come from anywhere.
namespace ps2 {

struct Broken : std::runtime_error {
    using std::runtime_error::runtime_error;
};

constexpr uint32_t kHeaderSize = 0x80;

class Image {
public:
    // The PS2's file, without its header. Throws when it is not one.
    explicit Image(const std::vector<uint8_t>& file) {
        if (file.size() < kHeaderSize + 0x10) throw Broken("too small");
        uint32_t head[4];
        std::memcpy(head, file.data(), sizeof(head));
        if (head[3] > file.size() - kHeaderSize) throw Broken("cut short");
        base_ = head[0];
        version_ = head[1];
        count_ = head[2];
        bytes_.assign(file.begin() + kHeaderSize, file.begin() + kHeaderSize + head[3]);
    }

    // One without a header, as the page files hold them.
    Image(uint32_t base, std::vector<uint8_t> bytes) : base_(base), count_(1), bytes_(std::move(bytes)) {}

    // An empty one of the Xbox's.
    explicit Image(uint32_t base) : base_(base), count_(1) {}

    uint32_t Base() const { return base_; }
    uint32_t Version() const { return version_; }
    uint32_t Size() const { return uint32_t(bytes_.size()); }

    template <typename T = uint32_t>
    T Get(uint32_t at) const {
        T value;
        std::memcpy(&value, At(at, sizeof(T)), sizeof(T));
        return value;
    }
    template <typename T = uint32_t>
    void Set(uint32_t at, T value) {
        std::memcpy(const_cast<uint8_t*>(At(at, sizeof(T))), &value, sizeof(T));
    }
    const uint8_t* At(uint32_t at, uint32_t size) const {
        if (at > bytes_.size() || size > bytes_.size() - at) throw Broken("points outside of the file");
        return bytes_.data() + at;
    }
    uint8_t* At(uint32_t at, uint32_t size) {
        return const_cast<uint8_t*>(static_cast<const Image*>(this)->At(at, size));
    }
    bool Points(uint32_t value) const { return value >= base_ && value - base_ < bytes_.size(); }
    // where the pointer at `at` leads
    uint32_t Follow(uint32_t at) const {
        const uint32_t value = Get(at);
        if (!Points(value)) throw Broken("the pointer at " + std::to_string(at) + " leads nowhere");
        return value - base_;
    }
    void SetPointer(uint32_t at, uint32_t to) { Set(at, base_ + to); }
    std::string Text(uint32_t at) const {
        std::string out;
        for (char c; out.size() < 256 && (c = Get<char>(at + uint32_t(out.size()))) != 0;) out += c;
        return out;
    }

    // Room that is of no use any more: the file leaves it out.
    void Free(uint32_t at, uint32_t size) {
        At(at, size);
        uint32_t& known = free_[at];
        known = std::max(known, size);
    }
    // From now on `now` stands for what was at `old`: in the file, all that leads to the one leads to the other.
    void Replace(uint32_t old, uint32_t now) { replaced_[old] = now; }
    // Zeroed room at the end. Its address stays a multiple of `align`, up to 128, in the file.
    uint32_t Add(uint32_t size, uint32_t align = 16) {
        const uint32_t at = ((Size() + base_ + align - 1) & ~(align - 1)) - base_;
        if (at + uint64_t(size) > kMost) throw Broken("too large");
        bytes_.resize(at + size, 0);
        return at;
    }
    // The same, for what has no pointers in it.
    uint32_t AddPlain(uint32_t size, uint32_t align = 16) {
        const uint32_t at = Add(size, align);
        plain_[at] = size;
        return at;
    }

    // Says that there is a pointer at `at`. Once one is known, no other number is taken for a pointer.
    void Known(uint32_t at) { known_.insert(at); }

    // What it is by now, without a header.
    const std::vector<uint8_t>& Bytes() {
        LeaveOut();
        return bytes_;
    }
    std::vector<uint8_t> File(uint32_t version) {
        LeaveOut();
        const uint32_t size = (Size() + 15u) & ~15u, head[4] = {base_, version, count_, size};
        std::vector<uint8_t> out(kHeaderSize + size, 0);
        std::memcpy(out.data(), head, sizeof(head));
        std::memcpy(out.data() + kHeaderSize, bytes_.data(), bytes_.size());
        return out;
    }

private:
    static constexpr uint64_t kMost = 64u << 20;
    static constexpr uint32_t kStep = 128;  // of what is left out, so that no address loses its alignment

    // Closes the gaps that Free left. A pointer is one that is known, or told by its value: as a number of any other kind it would be one that
    // no vehicle has (as a fraction, less than 10^-34).
    void LeaveOut() {
        std::vector<std::pair<uint32_t, uint32_t>> gaps;  // from, to
        for (const auto& [at, size] : free_) {
            const uint32_t from = gaps.empty() ? at : std::max(at, gaps.back().second);
            const uint32_t step = at + size > from ? (at + size - from) / kStep * kStep : 0;
            if (step) gaps.emplace_back(from, from + step);
        }
        std::vector<uint32_t> before;  // how much is gone up to each gap's end
        for (uint32_t gone = 0; const auto& [from, to] : gaps) before.push_back(gone += to - from);

        auto plain = plain_.begin();
        size_t gap = 0;
        for (uint32_t at = 0; at + 4 <= Size(); at += 4) {
            while (gap < gaps.size() && gaps[gap].second <= at) ++gap;
            if (gap < gaps.size() && gaps[gap].first <= at) continue;
            while (plain != plain_.end() && plain->first + plain->second <= at) ++plain;
            if (plain != plain_.end() && plain->first <= at) continue;
            const uint32_t value = Get(at);
            if (!Points(value) || (!known_.empty() && !known_.contains(at))) continue;
            const auto other = replaced_.find(value - base_);
            const uint32_t to = other == replaced_.end() ? value - base_ : other->second;
            const auto after = std::ranges::upper_bound(gaps, to, {}, &std::pair<uint32_t, uint32_t>::second);
            SetPointer(at, after == gaps.begin() ? to : to - before[size_t(after - gaps.begin()) - 1]);
        }
        uint32_t out = 0, from = 0;
        for (const auto& [first, last] : gaps) {
            std::memmove(bytes_.data() + out, bytes_.data() + from, first - from);
            out += first - from;
            from = last;
        }
        std::memmove(bytes_.data() + out, bytes_.data() + from, Size() - from);
        bytes_.resize(out + Size() - from);
        free_.clear();
        plain_.clear();
        replaced_.clear();
        known_.clear();
    }

    uint32_t base_ = 0, version_ = 0, count_ = 0;
    std::vector<uint8_t> bytes_;
    std::map<uint32_t, uint32_t> free_, plain_;  // where, how much
    std::map<uint32_t, uint32_t> replaced_;
    std::unordered_set<uint32_t> known_;
};

}  // namespace ps2
