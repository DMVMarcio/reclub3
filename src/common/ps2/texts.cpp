#include "common/ps2/texts.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iterator>

#include "common/ps2/image.h"

namespace ps2 {
namespace {

constexpr uint32_t kAfterText = 10;  // two numbers and two bytes

class Reader {
public:
    explicit Reader(const std::vector<uint8_t>& file) : file_(file) {}
    void Go(size_t at) { at_ = at; }
    size_t At() const { return at_; }
    const uint8_t* Skip(size_t size) {
        if (at_ > file_.size() || size > file_.size() - at_) throw Broken("a table of texts that is cut short");
        const uint8_t* from = file_.data() + at_;
        at_ += size;
        return from;
    }
    template <typename T = uint32_t>
    T Next() {
        T value;
        std::memcpy(&value, Skip(sizeof(T)), sizeof(T));
        return value;
    }

private:
    const std::vector<uint8_t>& file_;
    size_t at_ = 0;
};

template <typename T>
void Put(std::vector<uint8_t>& out, T value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

bool Before(const std::string& a, const std::string& b) {
    return std::ranges::lexicographical_compare(
        a, b, {}, [](char c) { return std::tolower(uint8_t(c)); }, [](char c) { return std::tolower(uint8_t(c)); });
}

}  // namespace

const Texts::Record* Texts::Language::Find(uint32_t id) const {
    const auto found = places.find(id);
    return found == places.end() ? nullptr : &records[found->second];
}

Texts::Texts(const std::vector<uint8_t>& file) {
    Reader in(file);
    if (in.Next() != kLanguages) throw Broken("no table of texts");
    uint32_t starts[kLanguages];
    for (uint32_t& start : starts) start = in.Next();
    kind_ = in.Next();
    for (uint32_t left = in.Next(); left; --left) {
        const uint32_t size = in.Next();
        keys_.emplace_back(reinterpret_cast<const char*>(in.Skip(size)), size);
        in.Skip(1);
    }
    for (uint32_t i = 0; i < kLanguages; ++i) {
        if (starts[i] >= file.size()) continue;
        in.Go(starts[i]);
        for (uint32_t left = in.Next(); left; --left) {
            Record record;
            record.id = in.Next();
            record.where = in.Next<uint16_t>();
            const size_t from = in.At();
            in.Skip(in.Next());
            in.Skip(size_t(in.Next()) * 2);
            in.Skip(kAfterText);
            record.rest.assign(file.data() + from, file.data() + in.At());
            languages_[i].places[record.id] = languages_[i].records.size();
            languages_[i].records.push_back(std::move(record));
        }
    }
}

std::vector<uint8_t> Texts::File() const {
    std::vector<uint8_t> out;
    Put(out, kLanguages);
    out.resize(4 + kLanguages * 4);
    Put(out, kind_);
    Put(out, uint32_t(keys_.size()));
    for (const std::string& key : keys_) {
        Put(out, uint32_t(key.size()));
        out.insert(out.end(), key.begin(), key.end());
        out.push_back(0);
    }
    uint32_t starts[kLanguages];
    for (uint32_t i = 0; i < kLanguages; ++i) {
        starts[i] = uint32_t(out.size());  // the end, for one without records: those are the last
        if (languages_[i].records.empty()) continue;
        // two that are the same are there once
        const auto same = std::find_if(languages_.begin(), languages_.begin() + i,
                                       [&](const Language& other) { return other.records == languages_[i].records; });
        if (same != languages_.begin() + i) {
            starts[i] = starts[same - languages_.begin()];
            continue;
        }
        Put(out, uint32_t(languages_[i].records.size()));
        for (const Record& record : languages_[i].records) {
            Put(out, record.id);
            Put(out, record.where);
            out.insert(out.end(), record.rest.begin(), record.rest.end());
        }
    }
    std::memcpy(out.data() + 4, starts, sizeof(starts));
    return out;
}

uint32_t Texts::Take(const Texts& changed, const Texts& original) {
    uint32_t taken = 0;
    for (uint32_t i = 0; i < kLanguages; ++i) {
        Language& mine = languages_[i];
        if (mine.records.empty()) continue;
        for (const Record& record : changed.languages_[i].records) {
            const Record* before = original.languages_[i].Find(record.id);
            if (before && before->rest == record.rest) continue;
            ++taken;
            if (const auto place = mine.places.find(record.id); place != mine.places.end()) {
                Record& there = mine.records[place->second];
                there.where |= record.where;
                there.rest = record.rest;
            } else {
                mine.places[record.id] = mine.records.size();
                mine.records.push_back(record);
            }
        }
    }
    std::vector<std::string> all;
    std::ranges::set_union(keys_, changed.keys_, std::back_inserter(all), Before);
    if (taken) keys_ = std::move(all);
    return taken;
}

}  // namespace ps2
