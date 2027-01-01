#pragma once
#include <cstdint>
#include <vector>

#include "game/scene.h"

namespace people_falls {

struct Person {
    uint32_t at;
    scene::Vec3 place, ahead;
};
std::vector<Person> All();  // who walks the streets now
// throws one over, whether the option is on or not
void Knock(uint32_t person, const scene::Vec3& velocity);

void Forget();  // everybody who fell: the city goes, and its people

}  // namespace people_falls
