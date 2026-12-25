#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>

// The player's songs, read from .mp3, .ogg (Vorbis), .wav and .flac.
namespace song_file {

bool IsSong(const std::filesystem::path& file);  // by its ending

// a song being read from its beginning, as two channels at its own rate
class Reader {
public:
    virtual ~Reader() = default;
    virtual uint32_t Rate() const = 0;
    virtual uint32_t Read(float* pairs, uint32_t frames) = 0;  // fewer than asked for at its end
};
std::unique_ptr<Reader> Open(const std::filesystem::path& file);  // null for one that cannot be read

}  // namespace song_file
