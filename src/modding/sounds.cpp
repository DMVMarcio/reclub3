#include "modding/sounds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "audio/audio.h"
#include "common/music/song_file.h"
#include "common/volume.h"
#include "xdk/dsound.h"

namespace modding::sounds {

namespace {

constexpr size_t kMostAtOnce = 64, kMostFrames = size_t(48000) * 60 * 12;
constexpr float kFades = 1.0f / 480;  // a frame: a hundredth of a second, or it clicks

struct Sound {
    std::vector<float> pairs;
    uint32_t rate = 48000;
};
struct Voice {
    uint32_t id;
    const void* owner;
    std::shared_ptr<const Sound> sound;
    How how;
    double at = 0;
    float level = 0;  // as it fades in and out
    bool stops = false;
};

std::mutex g_lock;
std::list<Voice> g_voices;
std::map<std::filesystem::path, std::shared_ptr<const Sound>> g_sounds;  // the game's thread
View g_ears{};
bool g_paused = false;
uint32_t g_last = 0;

// how loud in each ear and behind
std::array<float, 3> Ears(const How& how) {
    if (!how.place) return {1, 1, 0};
    const Vec3 to = *how.place - g_ears.place;
    const float far = std::sqrt(Dot(to, to));
    if (far >= how.far) return {};
    const float rest = 1 - std::max(far - how.near, 0.0f) / std::max(how.far - how.near, 0.1f);
    const float loud = how.near / std::max(far, how.near) * std::min(rest * 3, 1.0f);
    const float side = far > 0.1f ? std::clamp(Dot(to, g_ears.across) / far, -1.0f, 1.0f) : 0;
    const float behind = far > 0.1f ? std::max(-Dot(to, g_ears.ahead) / far, 0.0f) : 0;
    return {loud * std::sqrt(0.5f * (1 - side * 0.85f)), loud * std::sqrt(0.5f * (1 + side * 0.85f)),
            loud * behind * 0.5f};
}

void Mix(float* bins, uint32_t frames) {
    std::unique_lock lock(g_lock, std::try_to_lock);
    if (!lock || g_voices.empty() || g_paused) return;
    const float part = float(volume::Shown(volume::kEffects)) / 100, game = part * part;
    for (Voice& v : g_voices) {
        const std::array<float, 3> ears = Ears(v.how);
        const float loud = v.how.volume * game;
        const double step = double(v.sound->rate) / audio::kRate * v.how.pitch;
        const size_t count = v.sound->pairs.size() / 2;
        for (uint32_t i = 0; i < frames; i++) {
            if (v.at >= double(count)) {
                if (!v.how.loop) {
                    v.stops = true, v.level = 0;
                    break;
                }
                v.at = std::fmod(v.at, double(count));
            }
            v.level = std::clamp(v.level + (v.stops ? -kFades : kFades), 0.0f, 1.0f);
            if (v.stops && v.level == 0) break;
            const size_t a = size_t(v.at), b = a + 1 < count ? a + 1 : v.how.loop ? 0 : a;
            const float t = float(v.at - double(a)), gain = loud * v.level;
            const float* p = v.sound->pairs.data();
            float left = p[a * 2] + (p[b * 2] - p[a * 2]) * t, right = p[a * 2 + 1] + (p[b * 2 + 1] - p[a * 2 + 1]) * t;
            if (v.how.place) left = right = (left + right) * 0.5f;  // from a place it is one sound
            float* bin = bins + size_t(i) * dsound::kMixBins;
            bin[0] += left * gain * ears[0];
            bin[1] += right * gain * ears[1];
            bin[4] += left * gain * ears[2];
            bin[5] += right * gain * ears[2];
            v.at += step;
        }
    }
    std::erase_if(g_voices, [](const Voice& v) { return v.stops && v.level == 0; });
}

std::shared_ptr<const Sound> Find(const std::filesystem::path& file) {
    if (const auto known = g_sounds.find(file); known != g_sounds.end()) return known->second;
    std::shared_ptr<Sound> sound;
    if (const auto reader = song_file::Open(file)) {
        sound = std::make_shared<Sound>();
        sound->rate = std::max(reader->Rate(), 1u);
        constexpr uint32_t kBlock = 4096;
        for (uint32_t got = kBlock; got == kBlock && sound->pairs.size() < kMostFrames * 2;) {
            const size_t at = sound->pairs.size();
            sound->pairs.resize(at + kBlock * 2);
            got = reader->Read(&sound->pairs[at], kBlock);
            sound->pairs.resize(at + size_t(got) * 2);
        }
        if (sound->pairs.empty()) sound = nullptr;
    }
    return g_sounds[file] = sound;
}

Voice* FindVoice(uint32_t id) {
    const auto at = std::ranges::find(g_voices, id, &Voice::id);
    return at == g_voices.end() ? nullptr : &*at;
}

}  // namespace

uint32_t Play(const void* owner, const std::filesystem::path& file, const How& how, bool& read) {
    std::shared_ptr<const Sound> sound = Find(file);
    read = sound != nullptr;
    if (!sound) return 0;
    std::lock_guard lock(g_lock);
    if (g_voices.size() >= kMostAtOnce) return 0;
    volume::SetMixed(Mix);
    g_voices.push_back({.id = ++g_last, .owner = owner, .sound = std::move(sound), .how = how});
    return g_last;
}

void Stop(uint32_t id) {
    std::lock_guard lock(g_lock);
    if (Voice* v = FindVoice(id)) v->stops = true;
}

bool Playing(uint32_t id) {
    std::lock_guard lock(g_lock);
    const Voice* v = FindVoice(id);
    return v && !v->stops;
}

void Change(uint32_t id, const How& how) {
    std::lock_guard lock(g_lock);
    if (Voice* v = FindVoice(id)) {
        const bool loop = v->how.loop;
        v->how = how;
        v->how.loop = loop;
    }
}

void StopAllOf(const void* owner) {
    std::lock_guard lock(g_lock);
    for (Voice& v : g_voices)
        if (v.owner == owner) v.stops = true;
    g_sounds.clear();  // files may have changed when the mod comes back
}

void Listen(const View& ears) {
    std::lock_guard lock(g_lock);
    g_ears = ears;
}

void Pause(bool paused) {
    std::lock_guard lock(g_lock);
    g_paused = paused;
}

}  // namespace modding::sounds
