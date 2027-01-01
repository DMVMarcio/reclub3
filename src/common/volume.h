#pragma once
#include <cstdint>

// How loud the port plays: the whole of it, and the game's own four volumes (src/game/volumes.cpp).
namespace volume {

inline uint32_t g_whole = 100;  // percent

enum Own { kEffects, kVoices, kMusic, kCar, kOwn };    // in the game's order
constexpr uint32_t kAsSaved = 255;                     // not chosen here yet: what the player's save says
constexpr uint32_t kFirst[kOwn] = {80, 100, 100, 60};  // of a new save
constexpr uint32_t kOwnStep = 10;                      // the game keeps tenths
inline uint32_t g_own[kOwn] = {kAsSaved, kAsSaved, kAsSaved, kAsSaved};
inline uint32_t g_heard[kOwn] = {kFirst[0], kFirst[1], kFirst[2], kFirst[3]};  // what the game has

inline uint32_t Shown(Own own) { return g_own[own] == kAsSaved ? g_heard[own] : g_own[own]; }

// sounds that are not the game's, added to its mix before all of it is made as loud as asked for: on the sound's thread,
// `frames` of dsound::kMixBins channels
void SetMixed(void (*mix)(float* bins, uint32_t frames));

void Init();  // before the sound output opens. MC3_VOLUME=5 plays test runs at 5% of it all

}  // namespace volume
