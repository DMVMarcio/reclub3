#pragma once
#include <array>
#include <cstdint>

// Where a car of another computer is at this instant, from the samples that came of it: the players, the rivals and the
// traffic all go through here. A sample carries the sender's own clock, and is shown a little late so that there is
// nearly always a later one to move towards.
namespace net_motion {

using Vec3 = std::array<float, 3>;
using Quat = std::array<float, 4>;  // x, y, z, w

// the rows of the game's 3x4 matrix, in its order; the third one points out of the back of a car
struct Pose {
    Vec3 right{1, 0, 0};
    Vec3 up{0, 1, 0};
    Vec3 back{0, 0, 1};
    Vec3 pos{};
};

struct Sample {
    double sent = 0;  // seconds of the sender's clock
    Vec3 pos{};
    Vec3 vel{};
    Vec3 spin{};  // radians a second, in the world
    Quat turn{0, 0, 0, 1};
    float speed = 0;
    uint8_t flags = 0;
    uint8_t life = 0;  // counts the times it was put somewhere else: there is nothing to pass through in between
};

bool Finite(const Vec3& v);
bool Finite(const Sample& s);
Sample Toward(const Sample& from, Sample to, float part);  // its place and turn; all else is that of `to`
float DistanceSquared(const Vec3& a, const Vec3& b);
float Dot(const Vec3& a, const Vec3& b);
Quat Turn(const Pose& pose);
Pose At(const Vec3& pos, const Quat& turn);

double Now();  // seconds; the clock of Sample::sent on the computer that sends
uint32_t NewEpoch();

// the sender's clock seen from here
class Clock {
public:
    Clock(double least, double most) : least_(least), most_(most) {}
    bool Take(uint16_t seq, uint32_t sent_ms, uint64_t received_ms);  // false for a packet that comes late or twice
    bool Known() const { return known_; }
    double Shown(double now) const;  // the sender's time to show now
    void Reset() { *this = Clock(least_, most_); }

private:
    double least_, most_;  // seconds that the picture stays behind
    bool known_ = false;
    uint16_t seq_ = 0;
    double ahead_ = 0;  // of the clock here over the sender's
    double unsteady_ = 0.015;
    double sent_ = 0, received_ = 0;
};

// The sender's time as it is shown, frame by frame. Each packet corrects what is known of the clocks, by up to some
// hundredths of a second: shown at once, that is a metre or two of a fast car. Here the time only runs a little faster
// or slower until it is right again.
class Playhead {
public:
    double Next(const Clock& clock, double now);  // once a frame
    void Reset() { *this = {}; }

private:
    bool known_ = false;
    double at_ = 0, last_ = 0, frame_ = 1.0 / 60;
};

class Track {
public:
    void Add(const Sample& sample);
    bool Empty() const { return !count_; }
    const Sample& Newest() const { return Back(0); }
    Sample Shown(double sent) const;  // at that time of the sender; not while Empty
    void Clear() { count_ = next_ = 0; }

private:
    static constexpr unsigned kKept = 16;
    const Sample& Back(unsigned n) const { return ring_[(next_ + kKept - 1 - n) % kKept]; }
    std::array<Sample, kKept> ring_{};
    unsigned count_ = 0, next_ = 0;
};

// Goes over to what a late packet says in place of jumping to it: a car went on by a guess for as long as there was no
// news, and the guess was wrong by some way.
class Glide {
public:
    Sample Next(Sample at, float seconds);  // once a frame; seconds since the last
    void Hold(const Sample& at) {  // it is here now, wherever the packets have it: the way back starts from there
        known_ = true;
        last_ = at;
    }
    void Reset() { *this = {}; }

private:
    bool known_ = false;
    Sample last_{};
};

}  // namespace net_motion
