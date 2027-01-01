#include "common/music/song_file.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#define DR_MP3_IMPLEMENTATION
#include <dr_mp3.h>
#define DR_WAV_IMPLEMENTATION
#include <dr_wav.h>
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_OGG
#include <dr_flac.h>
// last: it leaves macros of one letter behind
#define STB_VORBIS_NO_PUSHDATA_API
#include <stb_vorbis.c>

#ifndef _WIN32
// a path's characters are bytes there
#define drmp3_init_file_w drmp3_init_file
#define drwav_init_file_w drwav_init_file
#define drflac_open_file_w drflac_open_file
#endif

namespace song_file {

namespace {

// any number of channels to two: one plays on both sides, and of more the third, the centre, goes to both
template <class Fill>
uint32_t InPairs(uint32_t channels, float* pairs, uint32_t frames, Fill fill) {
    if (channels == 2) return fill(pairs, frames);
    thread_local std::vector<float> all;
    all.resize(size_t(frames) * channels);
    const uint32_t got = fill(all.data(), frames);
    for (uint32_t i = 0; i < got; i++) {
        const float* from = &all[size_t(i) * channels];
        const float centre = channels > 2 ? from[2] * 0.7071f : 0;
        pairs[i * 2] = from[0] + centre;
        pairs[i * 2 + 1] = from[channels > 1 ? 1 : 0] + centre;
    }
    return got;
}

class Mp3 : public Reader {
public:
    explicit Mp3(const std::filesystem::path& file) : open_(drmp3_init_file_w(&mp3_, file.c_str(), nullptr)) {}
    ~Mp3() override {
        if (open_) drmp3_uninit(&mp3_);
    }
    uint32_t Rate() const override { return open_ ? mp3_.sampleRate : 0; }
    uint32_t Read(float* pairs, uint32_t frames) override {
        return InPairs(mp3_.channels, pairs, frames,
                       [&](float* to, uint32_t n) { return uint32_t(drmp3_read_pcm_frames_f32(&mp3_, n, to)); });
    }

private:
    drmp3 mp3_{};
    bool open_;
};

class Wav : public Reader {
public:
    explicit Wav(const std::filesystem::path& file) : open_(drwav_init_file_w(&wav_, file.c_str(), nullptr)) {}
    ~Wav() override {
        if (open_) drwav_uninit(&wav_);
    }
    uint32_t Rate() const override { return open_ && wav_.channels ? wav_.sampleRate : 0; }
    uint32_t Read(float* pairs, uint32_t frames) override {
        return InPairs(wav_.channels, pairs, frames,
                       [&](float* to, uint32_t n) { return uint32_t(drwav_read_pcm_frames_f32(&wav_, n, to)); });
    }

private:
    drwav wav_{};
    bool open_;
};

class Flac : public Reader {
public:
    explicit Flac(const std::filesystem::path& file) : flac_(drflac_open_file_w(file.c_str(), nullptr)) {}
    ~Flac() override {
        if (flac_) drflac_close(flac_);
    }
    uint32_t Rate() const override { return flac_ && flac_->channels ? flac_->sampleRate : 0; }
    uint32_t Read(float* pairs, uint32_t frames) override {
        return InPairs(flac_->channels, pairs, frames,
                       [&](float* to, uint32_t n) { return uint32_t(drflac_read_pcm_frames_f32(flac_, n, to)); });
    }

private:
    drflac* flac_;
};

class Ogg : public Reader {
public:
    explicit Ogg(const std::filesystem::path& file) {
        FILE* in = _wfopen(file.c_str(), L"rb");
        if (!in) return;
        int error = 0;
        ogg_ = stb_vorbis_open_file(in, 1, &error, nullptr);
        if (!ogg_) std::fclose(in);
    }
    ~Ogg() override {
        if (ogg_) stb_vorbis_close(ogg_);
    }
    uint32_t Rate() const override { return ogg_ ? stb_vorbis_get_info(ogg_).sample_rate : 0; }
    uint32_t Read(float* pairs, uint32_t frames) override {
        uint32_t got = 0;
        while (got < frames) {
            const int n = stb_vorbis_get_samples_float_interleaved(ogg_, 2, pairs + got * 2, int(frames - got) * 2);
            if (n <= 0) break;
            got += uint32_t(n);
        }
        return got;
    }

private:
    stb_vorbis* ogg_ = nullptr;
};

template <class Kind>
std::unique_ptr<Reader> Make(const std::filesystem::path& file) {
    return std::make_unique<Kind>(file);
}

struct Format {
    const wchar_t* ending;
    std::unique_ptr<Reader> (*open)(const std::filesystem::path& file);
};
constexpr Format kFormats[] = {
    {L".mp3", Make<Mp3>}, {L".ogg", Make<Ogg>}, {L".wav", Make<Wav>}, {L".flac", Make<Flac>}};

const Format* FormatOf(const std::filesystem::path& file) {
    const std::wstring ending = file.extension().wstring();
    const auto found =
        std::ranges::find_if(kFormats, [&](const Format& f) { return !_wcsicmp(f.ending, ending.c_str()); });
    return found == std::end(kFormats) ? nullptr : &*found;
}

}  // namespace

bool IsSong(const std::filesystem::path& file) { return FormatOf(file) != nullptr; }

std::unique_ptr<Reader> Open(const std::filesystem::path& file) {
    constexpr uint32_t kLeastRate = 4000, kMostRate = 384000;
    const Format* format = FormatOf(file);
    std::unique_ptr<Reader> reader = format ? format->open(file) : nullptr;
    if (reader && (reader->Rate() < kLeastRate || reader->Rate() > kMostRate)) reader.reset();
    return reader;
}

}  // namespace song_file
