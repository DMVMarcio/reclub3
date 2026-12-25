#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>

// A song read ahead on a thread of its own, so that neither a slow drive nor a drive that has to wake up holds the
// game: 16 bits, two channels, 44100 Hz, as the game's own songs.
class SongStream {
public:
    static constexpr uint32_t kRate = 44100;

    explicit SongStream(const std::filesystem::path& file);
    ~SongStream();
    SongStream(const SongStream&) = delete;
    SongStream& operator=(const SongStream&) = delete;

    bool Ready() const;  // it can begin, or cannot be read and ends at once
    // Fewer than asked for: the song is over. When the drive falls behind, silence takes the place of what is missing
    size_t Read(int16_t* pairs, size_t frames);

private:
    struct Shared;
    std::shared_ptr<Shared> shared_;  // the thread's too, which may be waiting for the drive when the song is left
};
