#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "game/light_sources.h"
#include "game/motion.h"
#include "game/scene.h"
#include "gpu/texture.h"
#include "gpu/texturedumper.h"
#include "gpu/vertex.h"
#include "xdk/hle.h"

// The objects of mods in the city's picture. They are drawn among its buildings, as the game draws, so that all that
// comes over these comes over them: shadows, lamps, fog, reflections and rays. The game's library draws a triangle that
// stands for each piece, and the renderer puts the piece itself in its place: none of it takes the console's memory.
namespace mod_objects {

// game thread
bool Any();
void Send(X86Context& ctx, const scene::Camera& camera);
void AddLights(std::vector<light_sources::Light>& out);
struct Moving {  // for motion.cpp: what stands somewhere else than in the last picture
    uint32_t id;
    std::array<scene::Vec3, 3> axes;
    scene::Vec3 place, low, high;
};
std::vector<Moving> Moved();

// render thread
constexpr uint32_t kVariant = 32;                 // of the vertex shader
void Begin(const float* values, uint32_t count);  // which piece the next draw is, or none
bool Drawing();
bool Bends();  // it has another shape in each picture
void Dress(gpu::Assembled& geometry);
void Constants(float (*registers)[4]);
std::string Vertex(std::string hlsl);
uint32_t PicturesVersion();
bool WantsPicture(uint64_t key, const gpu::TextureDesc& d);
bool MakesPicture(uint64_t key);
gpu::texturedumper::Lookup MakePicture(uint64_t key, gpu::texturedumper::Image& image);

}  // namespace mod_objects
