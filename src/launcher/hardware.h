#pragma once
#include <string>

// What this computer can run, asked on a thread of its own as the launcher opens: it takes a few tenths of a second.
namespace launcher::hardware {

struct Card {
    std::string name;
    float memory = 0;  // GB of its own
    bool d3d12 = false;
    bool rays = false;         // ray tracing as src/raytracing needs it
    bool fsr3 = false;         // the library is there too
    bool fsr3_vulkan = false;  // for Vulkan it is built in
    bool fsr3_frames = false;  // its frame generation, built in
    bool dlss = false;         // a card made for it, with its library or not
    int frames = 0;            // pictures DLSS can make between two frames on it, likewise
};

// NVIDIA's RTX 40 series makes one picture between two frames and the 50 series up to five; the cards for workstations go
// by the name of their generation. Only a guess at what to offer: the library itself has the last word
int PicturesMade(const std::string& name);

Card Ask();  // here and now, as Windows or Linux tell it
void Start();
bool Known();
const Card& Get();  // empty until known
// tells the options what the renderer chosen could run, which the game itself finds out as it starts
void Offer();
void TakeBack();  // to what they say before the game has started

}  // namespace launcher::hardware
