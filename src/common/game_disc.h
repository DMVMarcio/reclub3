#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "kernel/disc.h"

// The game's files as the player has them, extracted or in a disc image, also before the game starts. Read only.
class GameDisc {
public:
    GameDisc();
    bool Load(const std::string& path, std::vector<uint8_t>& out) const;  // "flash/garage.xbck", from any thread

private:
    std::filesystem::path folder_;
    std::unique_ptr<kernel::Disc> image_;
};
