#pragma once

// Wheels, people, cameras and everything else that asks the game where the ground or a wall is find the solid objects of
// mods too.
namespace mod_ground {

// while it lives only the city itself is found
class CityOnly {
public:
    CityOnly();
    ~CityOnly();

private:
    bool was_;
};

}  // namespace mod_ground
