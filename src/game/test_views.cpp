#include "game/test_views.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "game/menus.h"
#include "game/net_session.h"
#include "game/race_cars.h"
#include "game/sun_moon.h"
#include "input/script.h"
#include "xdk/hle.h"

using namespace kernel;
using scene::operator+, scene::operator*;
using scene::Vec3;

namespace {

// the conditions of the city and those it goes to
constexpr uint32_t kConditions[] = {0x53F2E0, 0x53F2E4}, kHour = 4, kWeather = 8;

void ForceSky() {
    static const char* const text = std::getenv("MC3_SKY");
    uint32_t hour = 0, weather = 0;
    if (!text || std::sscanf(text, "%u %u", &hour, &weather) != 2) return;
    for (uint32_t at : kConditions)
        if (uint32_t conditions = R32(at)) W32(conditions + kHour, hour), W32(conditions + kWeather, weather);
}

// the item of a list parted by semicolons, empty past its end
std::string Item(std::string list, size_t number) {
    for (; number && !list.empty(); number--) {
        size_t end = list.find(';');
        list = end == std::string::npos ? "" : list.substr(end + 1);
    }
    return list.substr(0, list.find(';'));
}

// The city to load next, 0 San Diego, 1 Atlanta, 2 Detroit, 3 Tokyo: a save opens them one by one. Not the menus' own
void ForceCity() {
    static const char* const text = std::getenv("MC3_CITY");
    using namespace net_session;
    const uint32_t config = R32(kGameConfigNext), rules = R32(kGameRules);
    if (text && config && (rules == 1 || rules == 2)) W32(config + kCity, uint32_t(std::atoi(text)));
}

}  // namespace

bool test_views::Look(const Vec3& car, std::array<Vec3, 4>& view) {
    static const char* const text = std::getenv("MC3_LOOK");
    if (!text) return false;
    static const char* const at = std::getenv("MC3_LOOK_AT");
    constexpr double kEach = 2;
    double since = script::InCity() - (at ? std::atof(at) : 3);
    if (since < 0) return false;
    std::string item = Item(text, size_t(since / kEach));
    float yaw, pitch, up, back, side;
    if (std::sscanf(item.c_str(), "%f,%f,%f,%f,%f", &yaw, &pitch, &up, &back, &side) != 5) return false;
    if (yaw > 50) {
        const Vec3 light = sun_moon::Now().way;
        yaw = yaw - 100 + std::atan2(-light[2], light[0]);
    }
    const Vec3 ahead = {std::cos(pitch) * std::cos(yaw), std::sin(pitch), -std::cos(pitch) * std::sin(yaw)};
    const Vec3 across = {std::sin(yaw), 0, std::cos(yaw)};
    const Vec3 over = {-across[2] * ahead[1], across[2] * ahead[0] - across[0] * ahead[2], across[0] * ahead[1]};
    view = {across, over, ahead * -1, {}};
    if (size_t mark = item.find('@'); mark != std::string::npos) {
        view[3] = Vec3{up, back, side} + ahead * float(std::atof(item.c_str() + mark + 1) * std::fmod(since, kEach));
    } else {
        view[3] = car + Vec3{0, up, 0} + Vec3{ahead[0], 0, ahead[2]} * -back + across * side;
    }
    return true;
}

void test_views::Hurt(X86Context& ctx) {
    static const char* const text = std::getenv("MC3_HURT");
    static bool done = false;
    float dent = 0, scratch = 0;
    if (!text || done || script::InCity() < 2 || std::sscanf(text, "%f %f", &dent, &scratch) != 2) return;
    const auto cars = race_cars::List();
    if (cars.empty()) return;
    done = true;
    // see the damage of cars in game-internals.md; a zone keeps half of what it is given
    constexpr uint32_t kCar = 0xFFFFFFFC, kLooks = 0xC, kCustom = 0x2F0, kZones = 0x1828, kHurtZone = 0xEF6E0;
    const uint32_t custom = R32(R32(R32(cars[0].drawing + kCar) + kLooks) + kCustom);
    for (uint32_t zone = 0; zone < R32(custom + kZones); zone++)
        menus::ThisCall(ctx, kHurtZone, custom,
                        {zone, std::bit_cast<uint32_t>(dent), std::bit_cast<uint32_t>(scratch), 0});
}

// the city is put together, and later its sky and lights
X86_EXTERN_FUNC(__imp__sub_00021D30);
X86_FUNC(sub_00021D30) {
    ForceCity();
    ForceSky();
    __imp__sub_00021D30(ctx, base);
}
X86_EXTERN_FUNC(__imp__sub_00029FC0);
X86_FUNC(sub_00029FC0) {
    ForceSky();
    __imp__sub_00029FC0(ctx, base);
}
