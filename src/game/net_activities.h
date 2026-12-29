#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct X86Context;

namespace net_activities {

struct EventInfo {
    uint8_t city = 0;
    uint32_t event_id = 0;
    int16_t race_idx = -1;
    bool locally_eligible = true;
    bool is_tournament = false;
    bool is_hookman = false;
    uint32_t cash = 0;
    std::string name;
};

struct ReturnState {
    bool valid = false;
    uint8_t city = 0xFF;
    uint8_t rules = 0;
    std::array<float, 3> pos{};
};

void Tick(X86Context& ctx, uint32_t stage, uint32_t screen);
std::vector<EventInfo> AvailableEvents(uint8_t city);
bool IsLocallyEligible(uint8_t city, uint32_t event_id);
bool HasAppliedReward(uint32_t activity_id);
bool TryApplyRewardOnce(uint32_t activity_id, uint8_t city, uint32_t event_id);
ReturnState SavedReturn();
bool WaitingForPlayers();
void RequestReturnToCareerCruise(X86Context& ctx);

}  // namespace net_activities
