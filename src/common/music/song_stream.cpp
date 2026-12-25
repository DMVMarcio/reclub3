#include "common/music/song_stream.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "common/music/song_file.h"
#include "common/paths.h"
#include "core/log.h"
#include "xdk/resampler.h"

namespace {

constexpr size_t kAhead = SongStream::kRate * 4;  // frames kept ready
constexpr size_t kBegin = SongStream::kRate / 2;  // enough to begin with
constexpr uint32_t kPiece = 4096;                 // frames read from the file at once

// the file's samples at the game's rate
class Converter {
public:
    explicit Converter(song_file::Reader& from) : from_(from), rate_(from.Rate()) {
        while (rate_ > 2 * SongStream::kRate) {  // what is above the game's rate would come back as noise
            rate_ /= 2;
            halves_++;
        }
        step_ = double(rate_) / SongStream::kRate;
        for (std::vector<float>& side : in_) side.assign(kPoints / 2 - 1, 0.0f);
    }

    // adds to out until the song ends, at most this many frames
    void Read(std::vector<int16_t>& out, uint32_t frames) {
        for (uint32_t i = 0; i < frames; i++) {
            size_t at = size_t(at_);
            if (at + kPoints > in_[0].size()) {
                if (!Fill(at)) return;
                at = size_t(at_);
            }
            const float part = float(at_ - double(at));
            if (part == 0) {
                for (const std::vector<float>& side : in_) out.push_back(Whole(side[at + kPoints / 2 - 1]));
            } else {
                const dsound::Resampler between(part);
                for (const std::vector<float>& side : in_) out.push_back(Whole(between.Run(&side[at])));
            }
            at_ += step_;
        }
    }

    bool Over() const { return over_ && size_t(at_) + kPoints > in_[0].size(); }

private:
    static constexpr size_t kPoints = dsound::Resampler::kPoints;

    static int16_t Whole(float x) { return int16_t(std::lrint(std::clamp(x, -1.0f, 1.0f) * 32767.0f)); }

    // forgets the samples before `used` and reads until there is one more to make; false at the end
    bool Fill(size_t used) {
        used = std::min(used, in_[0].size());
        for (std::vector<float>& side : in_) side.erase(side.begin(), side.begin() + ptrdiff_t(used));
        at_ -= double(used);
        while (size_t(at_) + kPoints > in_[0].size()) {
            if (over_) return false;
            piece_.resize(size_t(kPiece) * 2);
            uint32_t got = from_.Read(piece_.data(), kPiece);
            over_ = got < kPiece;
            for (int half = 0; half < halves_; half++) {
                got /= 2;
                for (uint32_t i = 0; i < got * 2; i++) {
                    const uint32_t pair = i / 2 * 4 + i % 2;
                    piece_[i] = (piece_[pair] + piece_[pair + 2]) / 2;
                }
            }
            for (uint32_t i = 0; i < got * 2; i++) in_[i % 2].push_back(piece_[i]);
            if (over_)  // the last samples need some after them
                for (std::vector<float>& side : in_) side.insert(side.end(), kPoints / 2, 0.0f);
        }
        return true;
    }

    song_file::Reader& from_;
    uint32_t rate_;
    int halves_ = 0;
    double step_ = 1, at_ = 0;
    bool over_ = false;
    std::vector<float> in_[2], piece_;
};

}  // namespace

struct SongStream::Shared {
    std::filesystem::path file;
    std::mutex lock;
    std::condition_variable room;
    std::vector<int16_t> ready;  // pairs
    size_t taken = 0;            // of them, at the front
    bool over = false, leave = false, late = false;

    size_t Frames() const { return (ready.size() - taken) / 2; }

    void Run() {
        const std::unique_ptr<song_file::Reader> reader = song_file::Open(file);
        if (!reader) {
            LOGR("music: %s cannot be read", paths::Utf8(file.filename()).c_str());
            std::lock_guard guard(lock);
            over = true;
            return;
        }
        Converter converter(*reader);
        std::vector<int16_t> next;
        while (!converter.Over()) {
            next.clear();
            converter.Read(next, kPiece);
            std::unique_lock guard(lock);
            room.wait(guard, [&] { return leave || Frames() < kAhead; });
            if (leave) return;
            ready.erase(ready.begin(), ready.begin() + ptrdiff_t(std::exchange(taken, 0)));
            ready.insert(ready.end(), next.begin(), next.end());
        }
        std::lock_guard guard(lock);
        over = true;
    }
};

SongStream::SongStream(const std::filesystem::path& file) : shared_(std::make_shared<Shared>()) {
    shared_->file = file;
    std::thread([shared = shared_] { shared->Run(); }).detach();
}

SongStream::~SongStream() {
    std::lock_guard guard(shared_->lock);
    shared_->leave = true;
    shared_->room.notify_all();
}

bool SongStream::Ready() const {
    std::lock_guard guard(shared_->lock);
    return shared_->over || shared_->Frames() >= kBegin;
}

size_t SongStream::Read(int16_t* pairs, size_t frames) {
    std::lock_guard guard(shared_->lock);
    const size_t got = std::min(frames, shared_->Frames());
    std::copy_n(shared_->ready.data() + shared_->taken, got * 2, pairs);
    shared_->taken += got * 2;
    shared_->room.notify_all();
    if (got == frames || shared_->over) return got;
    std::fill_n(pairs + got * 2, (frames - got) * 2, int16_t(0));
    if (!std::exchange(shared_->late, true))
        LOGR("music: %s is read too slowly, with silences", paths::Utf8(shared_->file.filename()).c_str());
    return frames;
}
