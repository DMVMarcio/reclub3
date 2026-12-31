#include "common/ps2/sounds.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <numeric>
#include <span>
#include <sstream>

#include "common/ps2/image.h"

namespace ps2 {

namespace {

constexpr float kFull = 127;            // the PS2's volumes
constexpr float kQuieter = -2.9f;       // dB: the same engine on the Xbox's disc, next to the PS2's
constexpr uint32_t kBlock = 64;         // samples in one of the Xbox's ADPCM blocks
constexpr uint32_t kBlockBytes = 36;    // of one
constexpr size_t kNameSize = 16;        // of a bank, with its end
constexpr uint32_t kFastest = 0x3FFFF;  // samples a second that a wave bank can tell

using Bytes = std::span<const uint8_t>;

template <class T>
T Get(Bytes from, size_t at) {
    if (at + sizeof(T) > from.size()) throw Broken("a sound bank cut short");
    T out;
    std::memcpy(&out, from.data() + at, sizeof(T));
    return out;
}

Bytes Part(Bytes from, size_t at, size_t size) {
    if (at > from.size() || size > from.size() - at) throw Broken("a sound bank cut short");
    return from.subspan(at, size);
}

template <class T>
void Put(std::vector<uint8_t>& to, T value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    to.insert(to.end(), bytes, bytes + sizeof(T));
}

// One of the waves that sound together: they go round for as long as the sound lasts.
struct Wave {
    std::vector<float> loop;
    float rate = 0;
    float volume = 0;  // 0 to 1
    int side = 0;      // -1 left, 1 right
};

struct Sound {
    std::string name;
    float volume = 0;
    std::vector<Wave> waves;
};

// The PS2's ADPCM: 16 bytes with 28 samples. Its second byte: 1 the last one, 2 it goes round, 4 to here.
std::vector<float> Loop(Bytes data) {
    static constexpr int kFilters[][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    std::vector<float> out;
    size_t from = 0;
    int last = 0, before = 0;
    for (size_t at = 0; at + 16 <= data.size(); at += 16) {
        const uint8_t head = data[at], flags = data[at + 1];
        if (flags & 4) from = out.size();
        const auto& filter = kFilters[std::min(head >> 4, 4)];
        for (int i = 0; i < 28; ++i) {
            const int four = data[at + 2 + i / 2] >> (i % 2 * 4) & 15;
            const int step = (int16_t(uint16_t(four << 12)) >> std::min(head & 15, 12)) +
                             ((last * filter[0] + before * filter[1] + 32) >> 6);
            before = last;
            last = std::clamp(step, -32768, 32767);
            out.push_back(float(last));
        }
        if (!(flags & 1)) continue;
        if (!(flags & 2)) throw Broken("a sound that does not go round");
        out.erase(out.begin(), out.begin() + ptrdiff_t(from));
        return out;
    }
    throw Broken("a sound without an end");
}

// The speed at which the library plays a wave whose own note is `note`: sounds are played as note 60. Below zero the
// note is of 48 kHz, else of 44.1.
float Rate(int8_t note, int8_t fine) {
    return (note < 0 ? 48000.0f : 44100.0f) * std::exp2((60 - std::abs(int(note)) + fine / 128.0f) / 12);
}

// A bank: {count, size of the pairs} {place, size} of its table and of its waves. The table ("SBlk"): sounds of 12
// bytes, their grains of 8, and what the grains point to, for a tone 24 bytes.
class Bank {
public:
    explicit Bank(Bytes file) {
        table_ = Part(file, Get<uint32_t>(file, 8), Get<uint32_t>(file, 12));
        waves_ = Part(file, Get<uint32_t>(file, 16), Get<uint32_t>(file, 20));
        if (Get<uint32_t>(table_, 0) != 0x6B6C4253 || Get<uint32_t>(table_, 4) != 3) throw Broken("no sound bank");
    }

    Sound Read(uint32_t index, std::string name) const {
        if (index >= Get<uint16_t>(table_, 0x16)) throw Broken("a sound that its bank has not");
        const size_t at = Get<uint32_t>(table_, 0x1C) + size_t(index) * 12;
        Sound out{.name = std::move(name), .volume = Get<uint8_t>(table_, at) / kFull, .waves = {}};
        const size_t grains = Get<uint32_t>(table_, 0x20) + size_t(Get<uint32_t>(table_, at + 8));
        for (int i = 0; i < Get<uint8_t>(table_, at + 4); ++i) {
            const uint32_t grain = Get<uint32_t>(table_, grains + size_t(i) * 8);
            if (grain >> 24 == kWobble) continue;
            if (grain >> 24 != kTone) throw Broken("a sound that is more than its waves");
            out.waves.push_back(Tone(Get<uint32_t>(table_, 0x34) + size_t(grain & 0xFFFFFF)));
        }
        if (out.waves.empty()) throw Broken("a sound without waves");
        return out;
    }

private:
    // Kinds of grains. A wobble moves the tone and the volume a little, slower than one hears in an engine.
    static constexpr uint32_t kTone = 1, kWobble = 4;

    Wave Tone(size_t at) const {
        const int turned = Get<int16_t>(table_, at + 4) % 360;  // 90 to the right, 270 to the left
        const size_t data = Get<uint32_t>(table_, at + 16);
        if (data >= waves_.size()) throw Broken("a wave that its bank has not");
        return {.loop = Loop(waves_.subspan(data)),
                .rate = Rate(Get<int8_t>(table_, at + 2), Get<int8_t>(table_, at + 3)),
                .volume = Get<uint8_t>(table_, at + 1) / kFull,
                .side = turned == 0 || turned == 180 ? 0
                        : (turned + 360) % 360 < 180 ? 1
                                                     : -1};
    }

    Bytes table_, waves_;
};

// Whole blocks, so that it goes round without a gap: a little longer or shorter, and as much faster or slower.
void ToBlocks(Wave& wave) {
    const size_t had = wave.loop.size();
    const size_t has = std::max<size_t>((had + kBlock / 2) / kBlock, 1) * kBlock;
    std::vector<float> out(has);
    for (size_t i = 0; i < has; ++i) {
        const double at = double(i) * double(had) / double(has);
        const size_t whole = size_t(at);
        const float t = float(at - double(whole));
        auto sample = [&](size_t more) { return wave.loop[(whole + had + more - 1) % had]; };
        const float a = sample(0), b = sample(1), c = sample(2), d = sample(3);
        out[i] = b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
    }
    wave.rate = std::min(wave.rate * float(has) / float(had), float(kFastest));
    wave.loop = std::move(out);
}

constexpr std::array<int, 8> kFaster = {-1, -1, -1, -1, 2, 4, 6, 8};
constexpr std::array<int, 89> kSteps = {
    7,    8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,   28,
    31,   34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,  118,
    130,  143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,  494,
    544,  598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878, 2066,
    2272, 2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845, 8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

// The four bits that bring `now` nearest to `goal`, and what they make of it.
uint8_t Step(int goal, int& now, int& pace) {
    const int step = kSteps[size_t(pace)];
    uint8_t best = 0;
    int nearest = 0, off = 1 << 30;
    for (uint8_t four = 0; four < 16; ++four) {
        const int by = (step >> 3) + (four & 1 ? step >> 2 : 0) + (four & 2 ? step >> 1 : 0) + (four & 4 ? step : 0);
        const int got = std::clamp(four & 8 ? now - by : now + by, -32768, 32767);
        if (std::abs(got - goal) >= off) continue;
        off = std::abs(got - goal);
        nearest = got;
        best = four;
    }
    now = nearest;
    pace = std::clamp(pace + kFaster[best & 7], 0, int(kSteps.size()) - 1);
    return best;
}

// The Xbox's ADPCM: {first sample, pace, 0} and 64 times four bits, the last of them for the next block's first sample.
std::vector<uint8_t> Encode(const std::vector<float>& loop) {
    const size_t blocks = loop.size() / kBlock;
    std::vector<uint8_t> out(blocks * kBlockBytes);
    int pace = 0;
    for (int turn = 0; turn < 2; ++turn)  // the second one starts with the pace that the end has
        for (size_t block = 0; block < blocks; ++block) {
            auto goal = [&](size_t i) {
                return int(std::lround(std::clamp(loop[(block * kBlock + i) % loop.size()], -32768.0f, 32767.0f)));
            };
            uint8_t* to = &out[block * kBlockBytes];
            int now = goal(0);
            const int16_t first = int16_t(now);
            std::memcpy(to, &first, sizeof(first));
            to[2] = uint8_t(pace);
            for (size_t i = 0; i < kBlock; ++i) {
                const uint8_t four = Step(goal(i + 1), now, pace);
                to[4 + i / 2] = i % 2 ? uint8_t(to[4 + i / 2] | four << 4) : four;
            }
        }
    return out;
}

// {signature, version, places and sizes of: about the bank, about the waves, their names (none), the waves}
std::vector<uint8_t> WaveBank(const std::vector<Sound>& sounds, const std::array<char, kNameSize>& name) {
    std::vector<uint8_t> list, data;
    uint32_t count = 0;
    for (const Sound& sound : sounds) {
        const float loudest = std::ranges::max(sound.waves, {}, &Wave::volume).volume;
        for (Wave wave : sound.waves) {
            ToBlocks(wave);
            for (float& sample : wave.loop) sample *= loudest > 0 ? wave.volume / loudest : 0;
            const std::vector<uint8_t> bytes = Encode(wave.loop);
            Put(list, uint32_t(0x10002));  // as all of the disc's
            // ADPCM, one channel, samples a second
            Put(list, uint32_t(1 | 1 << 2 | uint32_t(std::lround(wave.rate)) << 5));
            Put(list, uint32_t(data.size()));
            Put(list, uint32_t(bytes.size()));
            Put(list, uint32_t(0));  // goes round from here,
            Put(list, uint32_t(bytes.size()));
            data.insert(data.end(), bytes.begin(), bytes.end());
            ++count;
        }
    }
    constexpr uint32_t kAbout = 40;
    std::vector<uint8_t> out = {'W', 'B', 'N', 'D'};
    const uint32_t waves = 2 * kAbout + uint32_t(list.size());
    for (const uint32_t value :
         {3u, kAbout, kAbout, 2 * kAbout, uint32_t(list.size()), 0u, 0u, waves, uint32_t(data.size()), 0u, count})
        Put(out, value);
    out.insert(out.end(), name.begin(), name.end());
    for (const uint32_t value : {24u, 64u, 4u, 0u}) Put(out, value);  // sizes of an entry and of a name, alignment
    out.insert(out.end(), list.begin(), list.end());
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

// XACT's number of a name, that it looks by first. The game asks by place, so one unknown does no harm.
uint16_t Number(const std::string& name) {
    static constexpr std::pair<const char*, uint16_t> kKnown[] = {
        {"HIGH_ENGINE", 1},   {"HIGH_TAIL", 13},    {"MID_ENGINE", 8},    {"MID_TAIL", 7},
        {"LOW_ENGINE", 2},    {"LOW_TAIL", 13},     {"IDLE_ENGINE", 9},   {"IDLE_TAIL", 6},
        {"HIGH_TAILPIPE", 4}, {"MID_TAILPIPE", 11}, {"LOW_TAILPIPE", 15}, {"IDLE_TAILPIPE", 8}};
    for (const auto& [known, number] : kKnown)
        if (name == known) return number;
    return 0;
}

// How loud a wave is at each of the Xbox's outputs, front left and right, center, bass, back, and the two effects', in
// hundredths of dB: as the disc's own engines have it.
void PutTrack(std::vector<uint8_t>& to, int side, uint32_t wave) {
    constexpr int16_t kOther = -2000, kMiddle = -200;
    const std::array<int16_t, 8> outputs = {int16_t(side > 0 ? kOther
                                                    : side   ? 0
                                                             : kMiddle),
                                            int16_t(side < 0 ? kOther
                                                    : side   ? 0
                                                             : kMiddle),
                                            -1000,
                                            -3000,
                                            -3500,
                                            -3500,
                                            -6400,
                                            -6400};
    for (const uint32_t value : {4u, 0xA1008u, 0u, 0x3E801u, 0x10u, 0x20u}) Put(to, value);
    for (uint16_t i = 0; i < outputs.size(); ++i) {
        Put(to, i);
        Put(to, outputs[i]);
    }
    for (const uint32_t value : {0xAu, 0xCu, 0xF0000u, 0u, 0x1FF0020u, 0u, 0xFFFF0004u, wave}) Put(to, value);
}

// CRC-16 of X.25, over all that comes after it
uint16_t Check(Bytes data) {
    uint16_t out = 0xFFFF;
    for (const uint8_t byte : data) {
        out ^= byte;
        for (int i = 0; i < 8; ++i) out = uint16_t(out >> 1 ^ (out & 1 ? 0x8408 : 0));
    }
    return uint16_t(~out);
}

// {signature, version, check, places of: the wave bank's name, the tracks' list, 40 bytes of nothing; size, counts,
// name}, cues (20 bytes), sounds (20), names, the tracks' list, tracks (88)
std::vector<uint8_t> SoundBank(const std::vector<Sound>& sounds, const std::array<char, kNameSize>& name) {
    constexpr uint32_t kHeader = 56, kCue = 20, kSound = 20, kTrack = 88, kNothing = 40;
    const uint32_t count = uint32_t(sounds.size()), waves = kHeader + count * (kCue + kSound);
    std::vector<uint8_t> names(name.begin(), name.end()), cues, told, list, tracks;
    for (const Sound& sound : sounds) {
        Put(cues, uint32_t(cues.size() / kCue) << 16);
        Put(cues, uint32_t(waves + names.size()));
        Put(cues, ~0u);
        Put(cues, uint32_t(Number(sound.name)) << 16);
        Put(cues, 0x07FFFFFFu);
        const std::string full = sound.name + "_LP";
        names.insert(names.end(), full.c_str(), full.c_str() + full.size() + 1);
    }
    names.resize((names.size() + 3) & ~size_t(3));
    const uint32_t nothing = waves + uint32_t(names.size()), lists = nothing + kNothing;
    const size_t all = std::accumulate(sounds.begin(), sounds.end(), size_t(0),
                                       [](size_t sum, const Sound& sound) { return sum + sound.waves.size(); });
    for (const Sound& sound : sounds) {
        const float loudest = std::max(std::ranges::max(sound.waves, {}, &Wave::volume).volume * sound.volume, 1e-4f);
        Put(told, uint32_t(lists + list.size()));
        Put(told, int16_t(std::lround(100 * std::clamp(20 * std::log10(loudest) + kQuieter, -64.0f, 0.0f))));
        Put(told, int16_t(0));  // tone
        Put(told, uint32_t(sound.waves.size() | 0x3FF00));
        Put(told, 0xA0000u);
        Put(told, 0u);
        for (const Wave& wave : sound.waves) {
            Put(list, uint32_t((lists + all * 4 + tracks.size()) << 8 | 4));
            PutTrack(tracks, wave.side, uint32_t(tracks.size() / kTrack));
        }
    }
    std::vector<uint8_t> out = {'S', 'D', 'B', 'K'};
    for (const uint32_t value : {11u, waves, lists, nothing, uint32_t(lists + list.size() + tracks.size()), 0x100000u,
                                 count | count << 16, 0x10000u, 0u})
        Put(out, value);
    out.insert(out.end(), name.begin(), name.end());
    for (const auto* part : {&cues, &told, &names}) out.insert(out.end(), part->begin(), part->end());
    out.resize(out.size() + kNothing);
    for (const auto* part : {&list, &tracks}) out.insert(out.end(), part->begin(), part->end());
    const uint16_t check = Check(Bytes(out).subspan(8));
    std::memcpy(&out[6], &check, sizeof(check));
    return out;
}

std::string List(const std::vector<Sound>& sounds) {
    std::string out = "TD_FILE 3.0\r\nNUMSOUNDS " + std::to_string(sounds.size()) + "\r\n";
    for (size_t i = 0; i < sounds.size(); ++i)
        out += "\t" + sounds[i].name + "\r\n\t\t" + std::to_string(i) + "\r\n\t\t1\r\n";
    return out;
}

}  // namespace

bool IsEngineBank(const std::filesystem::path& file) {
    std::wstring name = file.filename().wstring();
    std::ranges::transform(name, name.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return name.ends_with(L".bnk") && (name.starts_with(L"e_") || name.starts_with(L"cycle_"));
}

XboxBank ConvertEngineBank(const std::vector<uint8_t>& bank, const std::string& list, const std::string& name) {
    const Bank from{Bytes(bank)};
    std::vector<Sound> sounds;
    std::istringstream in(list);
    std::string word, sound;
    uint32_t count = 0, index = 0, round = 0;
    in >> word >> word >> word >> count;  // TD_FILE 3.0 NUMSOUNDS <count>
    // <name> <place in the bank> <whether it goes round>. Those that do not are empty or somebody's tests: the Xbox's
    // banks lack them.
    for (uint32_t i = 0; i < count && in >> sound >> index >> round; ++i)
        if (round) sounds.push_back(from.Read(index, sound));
    if (sounds.empty() || sounds.size() > 0xFF) throw Broken("no list of its sounds");
    std::array<char, kNameSize> kept{};
    for (size_t i = 0; i < std::min(name.size(), kNameSize - 1); ++i)
        kept[i] = char(std::toupper(static_cast<unsigned char>(name[i])));
    return {.sounds = SoundBank(sounds, kept), .waves = WaveBank(sounds, kept), .list = List(sounds)};
}

}  // namespace ps2
