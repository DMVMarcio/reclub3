#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>

#include "modding/world.h"

// The sounds of mods, mixed with the game's: in both ears, or from a place in the city.
namespace modding::sounds {

struct How {
    float volume = 1, pitch = 1;
    bool loop = false;
    std::optional<Vec3> place;
    float near = 8, far = 250;  // metres up to which it is at its loudest, and from which it is not heard
};

// a file is read once and kept; `read` is false for one that cannot be. 0 when too many play
uint32_t Play(const void* owner, const std::filesystem::path& file, const How& how, bool& read);
void Stop(uint32_t id);  // fades out at once
bool Playing(uint32_t id);
void Change(uint32_t id, const How& how);  // all but `loop`
void StopAllOf(const void* owner);

void Listen(const View& ears);  // once a frame
void Pause(bool paused);

}  // namespace modding::sounds
