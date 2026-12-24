#include "common/archive.h"

#include <algorithm>
#include <cstring>

#include "core/log.h"
#include "kernel/kernel.h"

namespace {

constexpr uint32_t kMagic = 0x65766144;  // "Dave"
constexpr uint32_t kTable = 0x800;
constexpr char kAlphabet[] = "\0 #$()-./?0123456789_abcdefghijklmnopqrstuvwxyz~";

// Names in 6-bit codes, the lowest bits first. From 0x38 on, the first code takes a prefix from the name before
std::string UnpackName(const std::vector<uint8_t>& names, size_t at, const std::string& before) {
    size_t bit = at * 8;
    auto next = [&]() -> uint32_t {
        size_t byte = bit / 8;
        if (byte >= names.size()) return 0;
        uint32_t two = names[byte] | (byte + 1 < names.size() ? names[byte + 1] << 8 : 0);
        uint32_t code = two >> (bit % 8) & 0x3F;
        bit += 6;
        return code;
    };
    std::string name;
    uint32_t code = next();
    if (code >= 0x38) {
        name = before.substr(0, (next() - 32) * 8 + (code - 0x38));
        code = next();
    }
    for (; code; code = next()) name += code < sizeof(kAlphabet) - 1 ? kAlphabet[code] : '?';
    return name;
}

class Bits {
public:
    explicit Bits(const std::vector<uint8_t>& in) : in_(in) {}
    uint32_t Take(int count) {
        uint32_t value = 0;
        for (int i = 0; i < count; i++) value |= One() << i;
        return value;
    }
    uint32_t One() {
        size_t byte = at_ / 8;
        if (byte >= in_.size()) {
            ended_ = true;
            return 0;
        }
        return in_[byte] >> (at_++ % 8) & 1;
    }
    void ToByte() { at_ = (at_ + 7) & ~size_t(7); }
    bool Ended() const { return ended_; }

private:
    const std::vector<uint8_t>& in_;
    size_t at_ = 0;
    bool ended_ = false;
};

constexpr int kLongestCode = 15;

// canonical Huffman codes: how many of each length, and the symbols in code order
struct Codes {
    uint16_t count[kLongestCode + 1] = {};
    std::vector<uint16_t> symbols;

    explicit Codes(const std::vector<uint8_t>& lengths) {
        for (uint8_t length : lengths) count[length]++;
        count[0] = 0;
        for (int length = 1; length <= kLongestCode; length++)
            for (size_t i = 0; i < lengths.size(); i++)
                if (lengths[i] == length) symbols.push_back(uint16_t(i));
    }
    int Next(Bits& bits) const {  // -1 for no such code
        int code = 0, first = 0, index = 0;
        for (int length = 1; length <= kLongestCode; length++) {
            code |= int(bits.One());
            if (code - first < count[length]) return symbols[size_t(index + code - first)];
            index += count[length];
            first = (first + count[length]) << 1;
            code <<= 1;
        }
        return -1;
    }
};

std::pair<Codes, Codes> FixedCodes() {
    std::vector<uint8_t> literals(288, 8);
    std::fill(literals.begin() + 144, literals.begin() + 256, uint8_t(9));
    std::fill(literals.begin() + 256, literals.begin() + 280, uint8_t(7));
    return {Codes(literals), Codes(std::vector<uint8_t>(30, 5))};
}

bool SentCodes(Bits& bits, std::pair<Codes, Codes>& out) {
    constexpr uint8_t kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    size_t literals = bits.Take(5) + 257, distances = bits.Take(5) + 1, sent = bits.Take(4) + 4;
    std::vector<uint8_t> lengths(19, 0);
    for (size_t i = 0; i < sent; i++) lengths[kOrder[i]] = uint8_t(bits.Take(3));
    Codes of_lengths(lengths);
    lengths.clear();
    while (lengths.size() < literals + distances) {
        int symbol = of_lengths.Next(bits);
        if (symbol < 0 || bits.Ended() || (symbol == 16 && lengths.empty())) return false;
        if (symbol < 16)
            lengths.push_back(uint8_t(symbol));
        else if (symbol == 16)
            lengths.insert(lengths.end(), 3 + bits.Take(2), uint8_t(lengths.back()));
        else
            lengths.insert(lengths.end(), symbol == 17 ? 3 + bits.Take(3) : 11 + bits.Take(7), uint8_t(0));
    }
    lengths.resize(literals + distances);
    auto middle = lengths.begin() + std::ptrdiff_t(literals);
    out = {Codes({lengths.begin(), middle}), Codes({middle, lengths.end()})};
    return true;
}

bool InflateBlock(Bits& bits, const std::pair<Codes, Codes>& codes, std::vector<uint8_t>& out, size_t size) {
    constexpr uint16_t kLength[] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                    31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    constexpr uint8_t kLengthBits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                       2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    constexpr uint16_t kBack[] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                  33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                  1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    for (;;) {
        int symbol = codes.first.Next(bits);
        if (symbol < 0 || bits.Ended()) return false;
        if (symbol == 256) return true;
        if (symbol < 256) {
            out.push_back(uint8_t(symbol));
        } else {
            size_t of = size_t(symbol - 257);
            if (of >= std::size(kLength)) return false;
            size_t length = kLength[of] + bits.Take(kLengthBits[of]);
            int distance = codes.second.Next(bits);
            if (distance < 0 || distance >= int(std::size(kBack))) return false;
            size_t back = kBack[distance] + bits.Take(std::max(0, distance / 2 - 1));
            if (back > out.size()) return false;
            for (size_t i = 0; i < length; i++) out.push_back(uint8_t(out[out.size() - back]));
        }
        if (out.size() > size) return false;
    }
}

}  // namespace

bool Inflate(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
    size_t size = out.size();
    out.clear();
    out.reserve(size + 258);
    Bits bits(in);
    for (bool last = false; !last;) {
        last = bits.One();
        uint32_t kind = bits.Take(2);
        if (kind == 0) {
            bits.ToByte();
            uint32_t length = bits.Take(16);
            bits.Take(16);  // its complement
            for (uint32_t i = 0; i < length && !bits.Ended(); i++) out.push_back(uint8_t(bits.Take(8)));
        } else {
            std::pair<Codes, Codes> codes = FixedCodes();
            if (kind == 3 || (kind == 2 && !SentCodes(bits, codes))) return false;
            if (!InflateBlock(bits, codes, out, size)) return false;
        }
        if (bits.Ended() || out.size() > size) return false;
    }
    return out.size() == size;
}

bool Archive::ReadAt(uint64_t at, void* out, uint32_t size) {
    if (disc_) return kernel::MountedDisc()->Read(*disc_, at, out, size) == size;
    host_.clear();
    host_.seekg(std::streamoff(at));
    return bool(host_.read(static_cast<char*>(out), size));
}

bool Archive::Open(const std::string& file) {
    if (const kernel::Disc* disc = kernel::MountedDisc())
        disc_ = disc->Find(file);
    else
        host_.open(kernel::ResolvePath("D:\\" + file, 0), std::ios::binary);
    struct {
        uint32_t magic, count, table, names;
    } header;
    if ((!disc_ && !host_.is_open()) || !ReadAt(0, &header, sizeof(header)) || header.magic != kMagic) return false;
    struct Row {
        uint32_t name, offset, size, stored;
    };
    std::vector<Row> rows(header.count);
    std::vector<uint8_t> names(header.names);
    if (!ReadAt(kTable, rows.data(), uint32_t(rows.size() * sizeof(Row)))) return false;
    if (!ReadAt(kTable + header.table, names.data(), header.names)) return false;
    std::string name;
    for (const Row& row : rows) {
        name = UnpackName(names, row.name, name);
        entries_[name] = {row.offset, row.size, row.stored};
    }
    return true;
}

bool Archive::Read(const std::string& name, std::vector<uint8_t>& out) {
    auto found = entries_.find(name);
    if (found == entries_.end()) return false;
    const Entry& e = found->second;
    out.resize(e.size);
    if (e.stored >= e.size) return ReadAt(e.offset, out.data(), e.size);
    std::vector<uint8_t> packed(e.stored);
    return ReadAt(e.offset, packed.data(), e.stored) && Inflate(packed, out);
}
