#include "game/net_leads.h"

#include <cmath>

#include "common/party.h"
#include "common/party_career.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_career.h"
#include "game/net_cars.h"
#include "game/net_events.h"
#include "game/net_first_player.h"
#include "game/net_rivals.h"
#include "game/net_session.h"

using namespace net_session;
using menus::ThisCall;
using party::Lead;

namespace {

constexpr uint32_t kRace = 0x533E24, kSlotEvents = 0x12E0;  // [+4]: the city, with 12 bytes for each rival it shows

// of a driver
constexpr uint32_t kFollower = 0x1BC;                      // the player that it leads
constexpr uint32_t kState = 0x1C0;                         // 0 until it is challenged, from 4 on not one who leads
constexpr uint32_t kLost = 0x1C4;                          // uint8: that one has stayed behind for too long
constexpr uint32_t kPatience = 0x1D4, kWaits = 0x1B8;      // float: seconds he may, and has left
constexpr uint32_t kKind = 0x1D8, kOnTheSpot = 2;          // 0 leads to the start, 1 meets there, 2 races from here
constexpr uint32_t kPause = 0x250;                         // float: seconds in which it takes no challenge
constexpr uint32_t kArrived = 0x2C;                        // of its class: thiscall()
constexpr uint32_t kDriverFrame = 0x1E5570;                // thiscall()
constexpr uint32_t kReset = 0x1E5B30;                      // thiscall(): drives about again
constexpr uint32_t kDriverPlace = 0x1E9340;                // thiscall(): its place
constexpr uint32_t kReach = 0x4B2ABC, kHeight = 0x4B2AC0;  // float: metres from which the lights are seen
constexpr uint32_t kNoGoCount = 0x534110;                  // of the places near which none takes a challenge
constexpr uint32_t kFlashArmed = 0x5341A0;                 // uint8: the lights have been off since they were last taken
constexpr uint32_t kBeside = 0x46AA50;                     // float: square metres within which the player has arrived

// of the city
constexpr uint32_t kFollowed = 0x1258, kMetThere = 0x125C;        // int32: the rival who leads, or -1
constexpr uint32_t kFirstRecord = 0x98, kBusy = 4, kGone = 0x5D;  // uint8 each: the first player is in a race

constexpr uint32_t kPlayerCar = 0x14, kCarSim = 8, kSimHolds = 0x15C;

constexpr double kForAnAnswer = 6;  // seconds in which the room's vote has to begin
constexpr double kTries = 1;        // seconds in which the rival has to take the challenge

struct {
    uint32_t seq = 0;
    Lead::Phase phase = Lead::None;
    uint16_t race = 0;
    uint32_t slot = 0;  // which of the city's rivals
    bool begun = false, mine = false, asked = false, voted = false;
    double since = 0;
} g_lead;
uint32_t g_flash = 0;      // the last that the host has looked at
bool g_beginning = false;  // the driver's frame is ours to have it take the challenge

uint32_t TheCity() {
    const uint32_t race = R32(kRace);
    return race && Online() && OpenCity() ? R32(race + 4) : 0;
}

uint32_t Driver(uint32_t slot) {
    const uint32_t rival = Rival(slot), driver = rival ? R32(rival + kRivalDriver) : 0;
    return city_parts::Filled(driver) ? driver : 0;
}

uint32_t SlotOf(uint32_t driver) {
    uint32_t slot = 0;
    while (slot < RivalCount() && Driver(slot) != driver) slot++;
    return slot;
}

uint16_t EventOf(uint32_t slot) { return G<uint16_t>(TheCity() + kSlotEvents + slot * 12); }

bool Near(X86Context& ctx, uint32_t driver, uint32_t player, float squared) {
    const uint32_t place = ThisCall(ctx, kDriverPlace, driver, {}), matrix = CarMatrix(player);
    return place && matrix && net_motion::DistanceSquared(ReadPose(matrix).pos, ReadVec(place)) < squared;
}

bool Arrived(X86Context& ctx, uint32_t driver) { return ThisCall(ctx, R32(R32(driver) + kArrived), driver, {}) & 0xFF; }

// A value of the game's that is another for as long as this lives
template <class T>
class Instead {
public:
    Instead(uint32_t at, T value) : at_(at), was_(G<T>(at)) { G<T>(at) = value; }
    ~Instead() { G<T>(at_) = was_; }
    Instead(const Instead&) = delete;
    Instead& operator=(const Instead&) = delete;

private:
    uint32_t at_;
    T was_;
};

void Reset(X86Context& ctx) {
    for (uint32_t i = 0; i < RivalCount(); i++)
        if (const uint32_t driver = Driver(i); driver && R32(driver + kState)) ThisCall(ctx, kReset, driver, {});
    const uint32_t city = TheCity();
    if (city) W32(city + kFollowed, ~0u), W32(city + kMetThere, ~0u);
}

// Has a rival take the challenge of that player, wherever the two are here: its own frame does it, for a first player
// who flashes beside it
bool Begin(X86Context& ctx, uint32_t driver, uint32_t player) {
    const uint32_t flash = net_rivals::FlashOf(player), car = R32(player + kPlayerCar), city = TheCity();
    const uint32_t sim = city_parts::Filled(car) ? R32(car + kCarSim) : 0;
    if (!flash || !sim || !city) return false;
    Reset(ctx);
    const uint32_t record = city + kFirstRecord;
    const Instead first(R32(kPlayers) + 8, player);
    const Instead<uint8_t> lights(flash, 1), armed(kFlashArmed, 1), busy(record + kBusy, 0), gone(record + kGone, 0);
    const Instead reach(kReach, 1e6f), height(kHeight, 1e6f);
    const Instead no_go(kNoGoCount, 0u), holds(sim + kSimHolds, R32(sim + kSimHolds) & ~2u);
    G<float>(driver + kPause) = 0;
    g_beginning = true;
    ThisCall(ctx, kDriverFrame, driver, {});
    g_beginning = false;
    return R32(driver + kState) != 0;
}

void Tell(Lead::Phase phase, const Lead& lead) {
    party::SetLead({.race = lead.race, .by = lead.by, .game_slot = lead.game_slot, .phase = phase});
}

// The host's part: which challenge counts, and what has come of it
void Judge(X86Context& ctx, const party::Room& room) {
    if (g_flash != room.flash.seq) {
        g_flash = room.flash.seq;
        const party::Flash& flash = room.flash;
        if (!room.proposal.Voting() && flash.race && net_events::SlotOfRace(flash.race) < RivalCount() &&
            (room.members[0].presence == party::Presence::Empty ||
             party_career::CanStart(room, City(), flash.race).yes))
            return Tell(Lead::Leading, {.race = flash.race, .by = flash.by, .game_slot = flash.game_slot});
    }
    const Lead& lead = room.lead;
    if (lead.phase == Lead::None || lead.seq != g_lead.seq) return;
    if (!TheCity()) return Tell(Lead::None, lead);
    const double passed = net_motion::Now() - g_lead.since;
    const uint32_t driver = Driver(g_lead.slot);
    switch (lead.phase) {
        case Lead::Leading: {
            const uint32_t state = driver ? R32(driver + kState) : 0, player = Player(lead.game_slot);
            if (!state) {
                if (passed > kTries) Tell(Lead::None, lead);
            } else if (room.proposal.Voting()) {
                g_lead.voted |= room.proposal.race == lead.race;  // he waits, and the player has come to the start
            } else if (g_lead.voted) {
                Tell(Lead::None, lead);
            } else if (state < 4 && player && Arrived(ctx, driver) && Near(ctx, driver, player, G<float>(kBeside))) {
                Tell(Lead::Arrived, lead);
            }
            break;
        }
        case Lead::Arrived:
            if (room.proposal.Voting())
                g_lead.voted = true;
            else if (g_lead.voted || passed > kForAnAnswer)
                Tell(Lead::None, lead);
            break;
        default:
            if (passed > kTries) Tell(Lead::None, lead);
    }
}

void Follow(X86Context& ctx, const party::Room& room) {
    const Lead& lead = room.lead;
    if (lead.seq != g_lead.seq) {
        const bool other = lead.race != g_lead.race || lead.phase < g_lead.phase;
        g_lead = {.seq = lead.seq,
                  .phase = lead.phase,
                  .race = lead.race,
                  .slot = net_events::SlotOfRace(lead.race),
                  .begun = g_lead.begun && !other,
                  .mine = lead.by == room.local,
                  .since = net_motion::Now()};
        LOGI("net_leads: race %d of city %u, phase %u, for player %u", party::RaceIndex(lead.race),
             unsigned(party::RaceCity(lead.race)), unsigned(lead.phase), lead.by + 1);
    }
    if (!TheCity()) return;
    const uint32_t driver = Driver(g_lead.slot);
    switch (g_lead.phase) {
        case Lead::Leading:
            // not again once it has gone its way: what ends it is the host's to say
            if (!g_lead.begun && driver && net_motion::Now() - g_lead.since < kTries)
                if (const uint32_t player = Player(lead.game_slot)) g_lead.begun = Begin(ctx, driver, player);
            break;
        case Lead::Arrived:
            if (g_lead.mine && !g_lead.asked && driver) {
                g_lead.asked = true;
                net_career::Ask(ctx, EventOf(g_lead.slot));
            }
            break;
        case Lead::Lost:
            if (g_lead.mine && g_lead.begun && driver && R32(driver + kState)) {
                G<uint8_t>(driver + kLost) = 1;  // the city's frame tells the player
                break;
            }
            [[fallthrough]];
        case Lead::None:
            if (std::exchange(g_lead.begun, false)) Reset(ctx);
    }
}

// Whether the room says whom they lead. A guest whose host is somewhere else has them for itself
bool RoomLeads() { return party::Now().In() && (Hosting() || !net_cars::DrivenHere()); }

}  // namespace

namespace net_leads {

void Tick(X86Context& ctx, uint32_t stage) {
    if (!party::Active()) {
        g_lead = {};
        g_flash = 0;
        return;
    }
    if (stage != kCityStage) return;
    const party::Room room = party::Snapshot();
    if (room.state == party::State::Hosting) Judge(ctx, room);
    if (RoomLeads()) Follow(ctx, party::Snapshot());
}

}  // namespace net_leads

// One who drives about, each frame: thiscall(). It looks for the lights while it leads nobody
X86_EXTERN_FUNC(__imp__sub_001E5570);
X86_FUNC(sub_001E5570) {
    const uint32_t driver = ctx.ecx;
    if (g_beginning || !net_career::Ours() || !OpenCity()) return __imp__sub_001E5570(ctx, base);
    const FirstPlayer here;
    const uint32_t slot = SlotOf(driver), player = LocalPlayer(), flash = net_rivals::FlashOf(player);
    if (R32(driver + kState) || slot >= RivalCount()) return __imp__sub_001E5570(ctx, base);
    const uint8_t armed = std::exchange(G<uint8_t>(kFlashArmed), uint8_t(0));
    __imp__sub_001E5570(ctx, base);
    G<uint8_t>(kFlashArmed) = armed;
    const float reach = G<float>(kReach);
    if (!armed || !flash || !G<uint8_t>(flash) || G<float>(driver + kPause) > 0 ||
        !Near(ctx, driver, player, reach * reach))
        return;
    G<uint8_t>(kFlashArmed) = 0;
    const uint16_t event = EventOf(slot);
    if (R32(driver + kKind) == kOnTheSpot || !net_career::Allowed(ctx, event))
        net_career::Ask(ctx, event);  // or hears why not
    else if (RoomLeads())
        party::FlashAt(net_events::RaceOfSlot(slot), uint8_t(LocalSlot()));
    else
        Begin(ctx, driver, player);
}

// The career's city, each frame: thiscall(). It looks at 0x1D9350 which race or rival the first player is near, and
// counts how long the one that is led may stay behind
X86_EXTERN_FUNC(__imp__sub_001D9330);
X86_FUNC(sub_001D9330) {
    const FirstPlayer here;
    const uint32_t driver = net_career::Ours() && g_lead.phase == Lead::Leading ? Driver(g_lead.slot) : 0;
    if (!driver || !R32(driver + kState) || !RoomLeads()) return __imp__sub_001D9330(ctx, base);
    if (G<uint8_t>(driver + kLost) && !Hosting()) {  // for the host to say
        G<uint8_t>(driver + kLost) = 0;
        G<float>(driver + kWaits) = 0.01f;
    }
    if (g_lead.mine) return __imp__sub_001D9330(ctx, base);
    const Instead waits(driver + kWaits, G<float>(driver + kPatience));  // the count is for another player
    __imp__sub_001D9330(ctx, base);
}

// The rival has come to the start with the player: thiscall(event)
X86_EXTERN_FUNC(__imp__sub_001D65C0);
X86_FUNC(sub_001D65C0) {
    if (!net_career::Ours()) return __imp__sub_001D65C0(ctx, base);
    if (!RoomLeads()) net_career::Ask(ctx, G<uint16_t>(ctx.esp + 4));
    Return(ctx, 0, 1);
}

// The player has lost sight of him: thiscall(rival)
X86_EXTERN_FUNC(__imp__sub_001D7750);
X86_FUNC(sub_001D7750) {
    if (net_career::Ours() && RoomLeads() && g_lead.phase == Lead::Leading) {
        if (Hosting()) Tell(Lead::Lost, party::Snapshot().lead);
        if (!g_lead.mine) {
            Reset(ctx);
            g_lead.begun = false;
            return Return(ctx, 0, 1);
        }
    }
    __imp__sub_001D7750(ctx, base);
}
