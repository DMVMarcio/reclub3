#pragma once
#include <cstdint>
#include <string>

// What the installed texture packs hold, counted on a thread of its own.
namespace launcher::pack_count {

struct Count {
    uint32_t pictures = 0;
    uint64_t bytes = 0;
    uint32_t hidden = 0;  // pictures of packs that are on and go before it have their place
};

void Look();                                      // counts the packs in the list anew
void Sort();                                      // their order or what is on changed
bool Get(const std::string& folder, Count& out);  // false until it is counted

}  // namespace launcher::pack_count
