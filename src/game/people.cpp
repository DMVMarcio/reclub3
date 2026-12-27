// More people on the pavements. The city's file brings 50 of them made, which are put on the stretches of pavement
// around the player and taken away behind; each stretch has a most of its own. Here others are made beside those 50, by
// the same functions of the game, and the stretches take more.
#include <algorithm>
#include <iterator>
#include <utility>
#include <vector>

#include "common/draw_distance.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/people_falls.h"
#include "xdk/hle.h"

using namespace kernel;
using menus::ThisCall;

namespace {

// what puts people on the pavements
constexpr uint32_t kAround = 0x4, kPavements = 0x8, kPlaced = 0x2C, kMost = 0x30;
constexpr uint32_t kNear = 0x10;                    // of what is around: a list of polygons' numbers
constexpr uint32_t kPolygons = 0xC, kRooms = 0x1C;  // of the pavements
constexpr uint32_t kPolygonSize = 40, kKind = 0x22;
constexpr uint32_t kRoomSize = 3, kRoom = 1;  // for each polygon: how many are there, and the most
constexpr uint8_t kPlain = 0;
constexpr int kFullest = 9;

// what keeps the people: an array of those made, and a list of those that can be put somewhere
constexpr uint32_t kKeeper = 0x60;  // of all there is about people
constexpr uint32_t kMade = 0x8, kPersonSize = 0x190, kPersonBusy = 0x148, kBusy = 0x40;
constexpr uint32_t kMakeArray = 0x227880;   // thiscall(how many), of an array: where it is, its length and its room
constexpr uint32_t kMakePerson = 0x225DD0;  // thiscall(kind)
constexpr uint32_t kReset = 0x224520;       // thiscall(whether it keeps its place)
constexpr uint32_t kOffer = 0x2280C0;       // thiscall(person): puts it into the list
constexpr uint32_t kWalker = 0;             // a kind

// The two lists of people, those that wait and those that walk, have room for the 50 of the file, in whose memory they
// lie: the game can't make them longer.
constexpr uint32_t kLists[] = {0x14, 0x40};  // of what keeps the people: where a list is, its length and its room
constexpr uint32_t kTake = 0x1B3B90, kGive = 0x1B3C00;  // memory: cdecl

struct List {
    uint32_t at, first, room;  // as the file has it
};
uint32_t g_keeper = 0, g_extra = 0, g_extras = 0;  // whose they are, where they are, and how many
List g_lists[std::size(kLists)];

int Times() { return int(std::clamp(draw_distance::g_people_many, 100u, 200u)); }

void Make(X86Context& ctx, uint32_t keeper) {
    const uint32_t count = G<uint16_t>(keeper + kMade) * uint32_t(Times() - 100) / 100;
    if (!count) return;
    ctx.esp -= 8;
    const uint32_t array = ctx.esp;
    G<uint32_t>(array) = 0;
    G<uint32_t>(array + 4) = 0;
    ThisCall(ctx, kMakeArray, array, {count});
    const uint32_t made = R32(array);
    ctx.esp += 8;
    if (!made) return;
    for (size_t i = 0; i < std::size(kLists); i++) {
        List& list = g_lists[i] = {keeper + kLists[i], R32(keeper + kLists[i]), G<uint16_t>(keeper + kLists[i] + 6)};
        const uint32_t room = list.room + count, first = CallGuest(ctx, kTake, {room * 4});
        for (uint32_t n = 0; n < G<uint16_t>(list.at + 4) * 4u; n += 4) G<uint32_t>(first + n) = R32(list.first + n);
        G<uint32_t>(list.at) = first;
        G<uint16_t>(list.at + 6) = uint16_t(room);
    }
    g_keeper = keeper;
    g_extra = made;
    g_extras = count;
    for (uint32_t i = 0; i < count; i++) ThisCall(ctx, kMakePerson, made + i * kPersonSize, {kWalker});
}

}  // namespace

namespace {

// only the people of the file stay, in its own lists
void Unmake(X86Context& ctx) {
    for (const List& list : g_lists) {
        const uint32_t first = R32(list.at), count = G<uint16_t>(list.at + 4);
        uint32_t kept = 0;
        for (uint32_t n = 0; n < count && kept < list.room; n++) {
            const uint32_t person = R32(first + n * 4);
            if (person < g_extra || person >= g_extra + g_extras * kPersonSize)
                G<uint32_t>(list.first + kept++ * 4) = person;
        }
        G<uint32_t>(list.at) = list.first;
        G<uint16_t>(list.at + 4) = uint16_t(kept);
        G<uint16_t>(list.at + 6) = uint16_t(list.room);
        CallGuest(ctx, kGive, {first});
    }
    ThisCall(ctx, R32(R32(g_extra)), g_extra, {3});  // as an array is deleted
    g_keeper = g_extra = g_extras = 0;
}

}  // namespace

// All of the people can be put somewhere again: thiscall()
X86_EXTERN_FUNC(__imp__sub_00227FE0);
X86_FUNC(sub_00227FE0) {
    const uint32_t keeper = ctx.ecx;
    __imp__sub_00227FE0(ctx, base);
    if (g_keeper != keeper) Make(ctx, keeper);
    if (g_keeper != keeper) return;
    for (uint32_t person = g_extra; person < g_extra + g_extras * kPersonSize; person += kPersonSize) {
        ThisCall(ctx, kReset, person, {0});
        if (!(R32(person + kPersonBusy) & kBusy)) ThisCall(ctx, kOffer, keeper, {person});
    }
}

// The city goes, and its people: thiscall()
X86_EXTERN_FUNC(__imp__sub_002232B0);
X86_FUNC(sub_002232B0) {
    people_falls::Forget();
    if (const uint32_t people = R32(ctx.ecx); people && people + kKeeper == g_keeper) Unmake(ctx);
    __imp__sub_002232B0(ctx, base);
}

// Puts one more person on each polygon around the player that has room: thiscall()
X86_EXTERN_FUNC(__imp__sub_002273E0);
X86_FUNC(sub_002273E0) {
    const uint32_t self = ctx.ecx, pavements = R32(self + kPavements);
    const uint32_t near = R32(R32(self + kAround) + kNear), numbers = R32(near), rooms = R32(pavements + kRooms);
    const int times = Times();
    if (times <= 100 || !city_parts::Filled(numbers) || !city_parts::Filled(rooms))
        return __imp__sub_002273E0(ctx, base);
    static std::vector<std::pair<uint32_t, uint8_t>> was;
    was.clear();
    for (uint32_t i = 0; i < G<uint16_t>(near + 4); i++) {
        const uint32_t number = G<uint16_t>(numbers + i * 2);
        const uint8_t kind = G<uint8_t>(R32(pavements + kPolygons) + number * kPolygonSize + kKind);
        const uint32_t at = rooms + number * kRoomSize + kRoom;
        const int room = G<uint8_t>(at);
        was.push_back({at, uint8_t(room)});
        const int more = room * times / 100 + (kind == kPlain ? 1 : 0);
        G<uint8_t>(at) = uint8_t(std::max(room, std::min(more, kFullest)));
    }
    const uint32_t most = R32(self + kMost);
    G<uint32_t>(self + kMost) = most * uint32_t(times) / 100;
    __imp__sub_002273E0(ctx, base);
    G<uint32_t>(self + kMost) = most;
    for (const auto& [at, room] : was) G<uint8_t>(at) = room;
}
