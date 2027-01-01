#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "modding/model.h"

// What the game lets mods see and change. src/game/mod_world.cpp is the game behind it: nothing here knows an address.
// All of it is for the game's thread, while it runs a mod's script.
namespace modding {

using model::Vec3;

inline Vec3 operator+(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vec3 operator*(const Vec3& a, float f) { return {a[0] * f, a[1] * f, a[2] * f}; }
inline float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Hit {
    Vec3 place, normal;
};

struct Car {
    enum Kind : uint8_t { kPlayer, kOther, kRival, kTraffic } kind = kPlayer;  // kOther: another player's
    uint32_t id = 0;                                                           // the same while the car is there
    Vec3 across, up, ahead, place;
    Vec3 velocity{}, spin{};
    Vec3 low{}, high{};  // its box, along those three from its place
};

struct Person {
    uint32_t id = 0;
    Vec3 place, ahead;
};

struct View {
    Vec3 place, across, up, ahead;
    float wide = 1, high = 1;  // the slopes of the picture's edges
};

enum class Place : uint8_t { kMenu, kGarage, kCity, kRace };

// light of a mod's own, for the street and what stands on it
struct Light {
    Vec3 place{}, colour{1, 1, 1};
    float reach = 20;
};

class World {
public:
    virtual Place Where() = 0;
    virtual int City() = 0;                           // 0 San Diego, 1 Atlanta, 2 Detroit, 3 Tokyo; -1 for none
    virtual double Seconds() = 0;                     // of play: they stand still in a pause
    virtual bool InMenu() = 0;                        // one is open
    virtual int Hour() = 0;                           // 0 dawn, 1 midnight, 2 dusk
    virtual int Weather() = 0;                        // 0 clear, 1 cloudy, 2 rain
    virtual void NextSky(int hour, int weather) = 0;  // of the cities loaded from now on, -1 as the game has it

    virtual void SetPace(float pace) = 0;  // of this turn: 1 as it is, less for slow motion. Not in a party

    virtual std::optional<Hit> Between(const Vec3& from, const Vec3& to) = 0;  // the city's first surface

    virtual std::vector<Car> Cars() = 0;
    virtual void SetVelocity(const Car& car, const Vec3& velocity, const Vec3& spin) = 0;
    virtual void Put(const Car& car, const Vec3& place, const Vec3& ahead, const Vec3& up) = 0;
    virtual void Hurt(const Car& car, float dent, float scratch) = 0;
    virtual void Show(const Car& car, bool shown) = 0;  // not traffic
    virtual bool Remove(const Car& car) = 0;            // traffic alone
    virtual std::optional<uint32_t> Spawn(std::optional<uint32_t> model, const Vec3& place,
                                          const Vec3& ahead) = 0;  // a car of traffic, any without a model
    virtual uint32_t Models() = 0;                                 // of them, in this city

    virtual std::vector<Person> People() = 0;
    virtual void Knock(const Person& person, const Vec3& velocity) = 0;

    virtual View Camera() = 0;
    virtual void SetCamera(const std::optional<View>& view) = 0;  // none gives it back to the game

    virtual int64_t Money() = 0;
    virtual void Give(int32_t money) = 0;

    // the console's memory, for those who know the game's own structures. False past its end
    virtual bool Read(uint32_t address, void* to, uint32_t bytes) = 0;
    virtual bool Write(uint32_t address, const void* from, uint32_t bytes) = 0;

protected:
    ~World() = default;
};

}  // namespace modding
