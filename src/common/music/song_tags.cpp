#include "common/music/song_tags.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

namespace song_tags {

namespace {

constexpr uint32_t kMostText = 4096;  // bytes of a tag, no name is longer

using Bytes = std::vector<uint8_t>;

std::wstring Clean(std::wstring text) {
    text.resize(std::min(text.size(), text.find(L'\0')));
    for (wchar_t& c : text)
        if (c < 32) c = L' ';
    const size_t from = text.find_first_not_of(L' ');
    return from == text.npos ? L"" : text.substr(from, text.find_last_not_of(L' ') - from + 1);
}

std::wstring FromPage(UINT page, const uint8_t* text, size_t size) {
    const char* from = reinterpret_cast<const char*>(text);
    std::wstring out(size_t(MultiByteToWideChar(page, 0, from, int(size), nullptr, 0)), L'\0');
    MultiByteToWideChar(page, 0, from, int(size), out.data(), int(out.size()));
    return Clean(std::move(out));
}

std::wstring FromWide(const uint8_t* text, size_t size, bool big) {
    if (size >= 2 && text[0] + text[1] == 0xFE + 0xFF) {  // the mark of its order
        big = text[0] == 0xFE;
        text += 2;
        size -= 2;
    }
    std::wstring out;
    for (size_t i = 0; i + 1 < size; i += 2)
        out += wchar_t(big ? text[i] << 8 | text[i + 1] : text[i + 1] << 8 | text[i]);
    return Clean(std::move(out));
}

uint32_t Big(const uint8_t* at, int bytes, int bits = 8) {
    uint32_t out = 0;
    for (int i = 0; i < bytes; i++) out = out << bits | at[i];
    return out;
}
uint32_t Little(const uint8_t* at) { return at[0] | at[1] << 8 | at[2] << 16 | uint32_t(at[3]) << 24; }

class File {
public:
    explicit File(const std::filesystem::path& path) : in_(path, std::ios::binary) {}
    // fewer at the end
    Bytes At(uint64_t from, size_t size) {
        Bytes out(size);
        in_.clear();
        in_.seekg(std::streamoff(from));
        in_.read(reinterpret_cast<char*>(out.data()), std::streamsize(size));
        out.resize(size_t(in_.gcount()));
        return out;
    }
    uint64_t Size() {
        in_.clear();
        in_.seekg(0, std::ios::end);
        const std::streamoff size = in_.tellg();
        return size < 0 ? 0 : uint64_t(size);
    }

private:
    std::ifstream in_;
};

// ID3v2, at the front of a file or in a piece of a .wav
void Id3(File& file, uint64_t from, Tags& out) {
    const Bytes head = file.At(from, 10);
    if (head.size() < 10 || std::memcmp(head.data(), "ID3", 3) || head[3] < 2 || head[3] > 4) return;
    const int version = head[3], name = version == 2 ? 3 : 4, header = version == 2 ? 6 : 10;
    const uint64_t end = from + 10 + Big(&head[6], 4, 7);
    uint64_t at = from + 10;
    if (version > 2 && head[5] & 0x40) {  // more about the tag itself, whose size counts its own bytes from 2.4 on
        const Bytes size = file.At(at, 4);
        if (size.size() == 4) at += version == 4 ? Big(size.data(), 4, 7) : 4 + Big(size.data(), 4);
    }
    while (at + uint64_t(header) < end && (out.title.empty() || out.artist.empty())) {
        const Bytes frame = file.At(at, size_t(header));
        if (frame.size() < size_t(header) || !frame[0]) return;
        const uint32_t size = Big(&frame[size_t(name)], name, version == 4 ? 7 : 8);
        const std::string_view id(reinterpret_cast<const char*>(frame.data()), size_t(name));
        std::wstring* to = id == "TIT2" || id == "TT2"   ? &out.title
                           : id == "TPE1" || id == "TP1" ? &out.artist
                                                         : nullptr;
        if (to && size > 1) {
            const Bytes text = file.At(at + uint64_t(header), std::min(size, kMostText));
            if (text.size() > 1) {
                const uint8_t* first = &text[1];
                const size_t length = text.size() - 1;
                // 0 says Latin-1, but such tags are mostly in the code page of whoever wrote them
                *to = text[0] == 0   ? FromPage(CP_ACP, first, length)
                      : text[0] == 3 ? FromPage(CP_UTF8, first, length)
                                     : FromWide(first, length, text[0] == 2);
            }
        }
        at += uint64_t(header) + size;
    }
}

// ID3v1, the last 128 bytes
void OldId3(File& file, Tags& out) {
    const uint64_t size = file.Size();
    const Bytes tag = size < 128 ? Bytes() : file.At(size - 128, 128);
    if (tag.size() < 128 || std::memcmp(tag.data(), "TAG", 3)) return;
    if (out.title.empty()) out.title = FromPage(CP_ACP, &tag[3], 30);
    if (out.artist.empty()) out.artist = FromPage(CP_ACP, &tag[33], 30);
}

// the comments of .ogg and .flac
void Comments(const Bytes& from, size_t at, Tags& out) {
    auto number = [&]() -> uint32_t {
        if (at > from.size() || from.size() - at < 4) return 0;
        at += 4;
        return Little(&from[at - 4]);
    };
    const uint32_t writer = number();
    at += writer;
    for (uint32_t left = number(); left && at + 4 <= from.size(); left--) {
        const uint32_t size = number();
        if (size > from.size() - at) return;
        for (auto [name, to] : {std::pair{"title=", &out.title}, std::pair{"artist=", &out.artist}}) {
            const size_t length = std::strlen(name), used = std::min<size_t>(size, kMostText);
            if (used <= length || !to->empty()) continue;
            const char* text = reinterpret_cast<const char*>(from.data()) + at;
            if (!_strnicmp(text, name, length)) *to = FromPage(CP_UTF8, &from[at + length], used - length);
        }
        at += size;
    }
}

void Ogg(File& file, Tags& out) {
    const Bytes head = file.At(0, 1 << 16);
    constexpr std::string_view kMark = "\3vorbis";
    const auto found = std::search(head.begin(), head.end(), kMark.begin(), kMark.end());
    if (found != head.end()) Comments(head, size_t(found - head.begin()) + kMark.size(), out);
}

void Flac(File& file, Tags& out) {
    if (const Bytes mark = file.At(0, 4); mark.size() < 4 || std::memcmp(mark.data(), "fLaC", 4)) return;
    for (uint64_t at = 4;;) {
        const Bytes head = file.At(at, 4);
        if (head.size() < 4) return;
        const uint32_t size = Big(&head[1], 3);
        if ((head[0] & 0x7F) == 4) return Comments(file.At(at + 4, size), 0, out);
        if (head[0] & 0x80) return;  // the last one
        at += 4 + uint64_t(size);
    }
}

void Wav(File& file, Tags& out) {
    for (uint64_t at = 12;;) {
        const Bytes head = file.At(at, 12);
        if (head.size() < 8) return;
        const uint32_t size = Little(&head[4]);
        if (!_strnicmp(reinterpret_cast<const char*>(head.data()), "id3 ", 4)) Id3(file, at + 8, out);
        if (head.size() == 12 && !std::memcmp(head.data(), "LIST", 4) && !std::memcmp(&head[8], "INFO", 4)) {
            const Bytes list = file.At(at + 12, std::min<uint32_t>(size, 1 << 16));
            for (size_t i = 0; i + 8 <= list.size();) {
                const uint32_t length = Little(&list[i + 4]);
                if (length > list.size() - i - 8) break;
                std::wstring* to = !std::memcmp(&list[i], "INAM", 4)   ? &out.title
                                   : !std::memcmp(&list[i], "IART", 4) ? &out.artist
                                                                       : nullptr;
                if (to && length && to->empty()) *to = FromPage(CP_ACP, &list[i + 8], std::min(length, kMostText));
                i += 8 + size_t(length) + length % 2;
            }
        }
        at += 8 + uint64_t(size) + size % 2;
    }
}

struct Kept {
    std::mutex lock;
    std::map<std::filesystem::path, Tags> tags;
    std::deque<std::filesystem::path> waiting;
    bool running = false;
};
// never taken down: its thread may still be reading as the program ends
Kept& All() {
    static Kept& kept = *new Kept;
    return kept;
}

void Work() {
    Kept& kept = All();
    for (;;) {
        std::filesystem::path file;
        {
            std::lock_guard guard(kept.lock);
            while (!kept.waiting.empty() && kept.tags.contains(kept.waiting.front())) kept.waiting.pop_front();
            if (kept.waiting.empty()) {
                kept.running = false;
                return;
            }
            file = kept.waiting.front();
        }
        Tags tags = Read(file);
        std::lock_guard guard(kept.lock);
        kept.tags.emplace(std::move(file), std::move(tags));
    }
}

void Begin(Kept& kept) {  // locked
    if (!std::exchange(kept.running, true)) std::thread(Work).detach();
}

}  // namespace

Tags FromName(const std::filesystem::path& file) {
    std::wstring name = Clean(file.stem().wstring());
    std::ranges::replace(name, L'_', L' ');
    // the track's number: 01 - Name, 01. Name
    size_t at = 0;
    while (at < name.size() && at < 3 && iswdigit(name[at])) at++;
    const size_t text = name.find_first_not_of(L" .-", at);
    if (at && text != name.npos && text > at) name.erase(0, text);
    const size_t dash = name.find(L" - ");
    if (dash == name.npos || !dash) return {name, L""};
    return {Clean(name.substr(dash + 3)), Clean(name.substr(0, dash))};
}

Tags Read(const std::filesystem::path& path) {
    Tags out;
    File file(path);
    const std::wstring ending = path.extension().wstring();
    if (!_wcsicmp(ending.c_str(), L".mp3")) {
        Id3(file, 0, out);
        if (out.title.empty()) OldId3(file, out);
    } else if (!_wcsicmp(ending.c_str(), L".ogg")) {
        Ogg(file, out);
    } else if (!_wcsicmp(ending.c_str(), L".flac")) {
        Flac(file, out);
    } else {
        Wav(file, out);
    }
    if (!out.title.empty()) return out;
    Tags name = FromName(path);
    if (!out.artist.empty()) name.artist = out.artist;
    return name;
}

bool Get(const std::filesystem::path& file, Tags& out) {
    Kept& kept = All();
    std::lock_guard guard(kept.lock);
    if (auto found = kept.tags.find(file); found != kept.tags.end()) {
        out = found->second;
        return true;
    }
    out = FromName(file);
    if (std::ranges::find(kept.waiting, file) == kept.waiting.end()) kept.waiting.push_front(file);
    Begin(kept);
    return false;
}

void ReadAhead(const std::vector<std::filesystem::path>& files) {
    Kept& kept = All();
    std::lock_guard guard(kept.lock);
    kept.waiting.insert(kept.waiting.end(), files.begin(), files.end());
    Begin(kept);
}

}  // namespace song_tags
