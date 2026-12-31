// Mods that add cars. The player's profile has room for what the player did to each kind of car, 127 of them, in two
// tables one after the other; a longer tune/vehicle/vehicle.lst writes over whatever follows them. The cars past the
// 127th get places of their own here. They are not in the saved game: a car that was bought is, in its garage.
#include <algorithm>

#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kProfile = 0x53F308, kProfileSize = 0x18340;
constexpr uint32_t kMakeProfile = 0x26CE90;             // its constructor, thiscall
constexpr uint32_t kLooks = 0x23F8, kLookSize = 0x108;  // the first table: parts and paint
constexpr uint32_t kDeeds = 0xA6F0, kDeedSize = 0x1BC;  // the second: what was unlocked and spent
constexpr uint32_t kSpent = 4;
constexpr uint32_t kPlaces = 127;

constexpr uint32_t kCarCount = 0x557EB4;     // how many are in vehicle.lst, 16 bits
constexpr uint32_t kResetLook = 0x26BD80;    // thiscall(car) of the profile: as it leaves the factory
constexpr uint32_t kAllocate = 0x1B3B90;     // cdecl(size)
constexpr uint32_t kMostCars = 2 * kPlaces;  // its number is kept in a byte at places

uint32_t g_more = 0;  // another profile, for its tables alone: its first car is the 128th

// The game multiplies a car's number by the size of a place and adds the table's address: past the last place, what
// it adds is moved so that it leads to the other profile
void Move(uint32_t& offset, uint32_t size) {
    if (g_more && offset >= kPlaces * size && offset < kMostCars * size) offset += g_more - kProfile - kPlaces * size;
}

template <class R>
void Look(R& offset) {
    uint32_t at = uint32_t(offset);
    Move(at, kLookSize);
    offset = R(at);
}

template <class R>
void Deed(R& offset) {
    uint32_t at = uint32_t(offset);
    Move(at, kDeedSize);
    offset = R(at);
}

// a number the game took for negative, its byte having a sign
template <class R>
void Whole(R& car) {
    uint32_t byte = uint32_t(car) & 0xFF;
    if (int32_t(car) < 0 && byte < G<uint16_t>(kCarCount)) car = R(byte);
}

}  // namespace

// Hooks after the products
void CarLookEax(X86Context& ctx, uint8_t*) { Look(ctx.eax); }
void CarLookEcx(X86Context& ctx, uint8_t*) { Look(ctx.ecx); }
void CarLookEdx(X86Context& ctx, uint8_t*) { Look(ctx.edx); }
void CarLookEsi(X86Context& ctx, uint8_t*) { Look(ctx.esi); }
void CarDeedEax(X86Context& ctx, uint8_t*) { Deed(ctx.eax); }
void CarDeedEcx(X86Context& ctx, uint8_t*) { Deed(ctx.ecx); }
void CarDeedEsi(X86Context& ctx, uint8_t*) { Deed(ctx.esi); }
void CarDeedEdi(X86Context& ctx, uint8_t*) { Deed(ctx.edi); }
void CarDeedEbp(X86Context& ctx, uint8_t*) { Deed(ctx.ebp); }

// Hooks after a car's number was read from a byte
void CarNumberEax(X86Context& ctx, uint8_t*) { Whole(ctx.eax); }
void CarNumberEbx(X86Context& ctx, uint8_t*) { Whole(ctx.ebx); }
void CarNumberEdx(X86Context& ctx, uint8_t*) { Whole(ctx.edx); }

// Every car as it leaves the factory: thiscall of the profile
X86_EXTERN_FUNC(__imp__sub_0026CAC0);
X86_FUNC(sub_0026CAC0) {
    const uint32_t profile = ctx.ecx, cars = G<uint16_t>(kCarCount);
    if (cars <= kPlaces || profile != kProfile) return __imp__sub_0026CAC0(ctx, base);
    G<uint16_t>(kCarCount) = kPlaces;
    __imp__sub_0026CAC0(ctx, base);
    if (!g_more) {
        LOGR("%u cars in vehicle.lst, %u have a place in the game's profile", cars, kPlaces);
        if (cars > kMostCars) LOGR("the cars past the %uth are left out", kMostCars);
        uint32_t more = CallGuest(ctx, kAllocate, {kProfileSize});
        if (!more) return;
        ctx.ecx = more;
        CallGuest(ctx, kMakeProfile, {});
        g_more = more;
    }
    G<uint16_t>(kCarCount) = uint16_t(std::min(cars, kMostCars));
    for (uint32_t car = kPlaces; car < std::min(cars, kMostCars); car++) {
        ctx.ecx = profile;
        CallGuest(ctx, kResetLook, {car});
        W32(g_more + kDeeds + (car - kPlaces) * kDeedSize + kSpent, 0);
    }
}

// Whether any car of the list may race: thiscall(2 arguments) of the race. It goes over the table itself, and then over
// the garage; those of the first places are enough to tell
X86_EXTERN_FUNC(__imp__sub_00154710);
X86_FUNC(sub_00154710) {
    const uint16_t cars = G<uint16_t>(kCarCount);
    G<uint16_t>(kCarCount) = uint16_t(std::min<uint32_t>(cars, kPlaces));
    __imp__sub_00154710(ctx, base);
    G<uint16_t>(kCarCount) = cars;
}
