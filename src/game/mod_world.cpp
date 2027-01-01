#include "game/mod_world.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "common/frame_rate.h"
#include "common/party.h"
#include "common/sandbox.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/city_rays.h"
#include "game/menus.h"
#include "game/mod_ground.h"
#include "game/mod_solids.h"
#include "game/net_cars.h"
#include "game/net_session.h"
#include "game/people_falls.h"
#include "game/race_cars.h"
#include "game/traffic_cars.h"
#include "game/weather.h"
#include "modding/runtime.h"

using namespace kernel;
using menus::ThisCall;
using modding::Car;
using modding::Dot;
using modding::operator+, modding::operator-, modding::operator*;
using modding::Vec3;
using net_motion::Pose;
using net_session::GuestMatrix;

namespace {

// of a racer, a player or a rival: its car; of that what moves it, its model and its body; see net_cars.cpp
constexpr uint32_t kCar = 0x14, kSim = 0x8, kModel = 0xC, kBody = 0x1C, kMatrix = 0x10, kModelShown = 0x12D;
constexpr uint32_t kCollider = 0x68, kColliderBody = 4, kColliderMotion = 0x10, kVelocity = 0x44, kSpin = 0x50;
constexpr uint32_t kDrawingsCar = 0xFFFFFFFC;     // of a race car's drawing
constexpr uint32_t kCareer = 0xC, kCash = 0xACC;  // as in sandbox.cpp
constexpr uint32_t kConditions = 0x53F2E0, kHour = 0x4;

Vec3 Away(const Vec3& v) { return v * -1; }

struct Parts {
    uint32_t car = 0, body = 0, collider = 0, motion = 0;
};
Parts PartsOf(uint32_t racer) {
    Parts p;
    p.car = racer ? R32(racer + kCar) : 0;
    if (!city_parts::Filled(p.car)) return {};
    p.body = R32(p.car + kBody);
    if (!city_parts::Filled(p.body)) return {};
    const uint32_t sim = R32(p.car + kSim), collider = city_parts::Filled(sim) ? R32(sim + kCollider) : 0;
    if (!city_parts::Filled(collider) || R32(collider + kColliderBody) != p.body) return p;
    p.collider = collider;
    const uint32_t motion = R32(collider + kColliderMotion);
    if (city_parts::Filled(motion) && R32(motion)) p.motion = motion;
    return p;
}

class Game final : public modding::World {
public:
    X86Context* ctx = nullptr;
    uint32_t stage = 0;

    void Look();  // at the cars, once a turn

    modding::Place Where() override {
        if (menus::InGarage()) return modding::Place::kGarage;
        if (stage != net_session::kCityStage || !net_session::CarMatrix(net_session::LocalPlayer()))
            return modding::Place::kMenu;
        return net_session::OpenCity() ? modding::Place::kCity : modding::Place::kRace;
    }
    int City() override {
        const uint8_t city = net_session::City();
        return city == party::kNoCity ? -1 : city;
    }
    double Seconds() override { return double(weather::Seconds()); }
    bool InMenu() override { return menus::InFront() != 0; }
    int Hour() override {
        const uint32_t conditions = R32(kConditions);
        return conditions ? int(R32(conditions + kHour)) : 0;
    }
    int Weather() override { return weather::Now(); }
    void NextSky(int hour, int kind) override { weather::g_next_hour = hour, weather::g_next_kind = kind; }
    void SetPace(float pace) override {
        if (!net_session::Online()) frame_rate::g_pace = pace;
    }

    std::optional<modding::Hit> Between(const Vec3& from, const Vec3& to) override {
        if (stage != net_session::kCityStage) return {};
        const mod_ground::CityOnly city;
        const auto hit = city_rays::Between(*ctx, from, to);
        if (!hit) return {};
        return modding::Hit{hit->place, hit->normal};
    }

    std::vector<Car> Cars() override { return cars_; }
    void SetVelocity(const Car& car, const Vec3& velocity, const Vec3& spin) override;
    void Put(const Car& car, const Vec3& place, const Vec3& ahead, const Vec3& up) override;
    void Hurt(const Car& car, float dent, float scratch) override {
        const Known* known = Find(car);
        if (known && car.kind != Car::kTraffic) race_cars::Hurt(*ctx, PartsOf(known->at).car, dent, scratch);
    }
    void Show(const Car& car, bool shown) override {
        const Known* known = Find(car);
        if (!known || car.kind == Car::kTraffic) return;
        const uint32_t model = R32(PartsOf(known->at).car + kModel);
        if (city_parts::Filled(model)) G<uint8_t>(model + kModelShown) = shown;
    }
    bool Remove(const Car& car) override {
        const Known* known = Find(car);
        if (!known || car.kind != Car::kTraffic) return false;
        traffic_cars::Remove(*ctx, known->at);
        return true;
    }
    std::optional<uint32_t> Spawn(std::optional<uint32_t> model, const Vec3& place, const Vec3& ahead) override;
    uint32_t Models() override {
        const uint32_t manager = traffic_cars::Manager();
        return manager ? G<uint16_t>(manager + traffic_cars::kModelCount) : 0;
    }

    std::vector<modding::Person> People() override {
        std::vector<modding::Person> out;
        if (stage != net_session::kCityStage) return out;
        for (const people_falls::Person& person : people_falls::All())
            out.push_back({person.at, person.place, person.ahead});
        return out;
    }
    void Knock(const modding::Person& person, const Vec3& velocity) override {
        people_falls::Knock(person.id, velocity);
    }

    modding::View Camera() override { return seen; }
    void SetCamera(const std::optional<modding::View>& view) override { asked = view; }

    int64_t Money() override {
        const uint32_t manager = R32(net_session::kCareerMgr), career = manager ? R32(manager + kCareer) : 0;
        return career ? G<int32_t>(career + kCash) : 0;
    }
    void Give(int32_t money) override { sandbox::RequestCash(money); }

    bool Read(uint32_t address, void* to, uint32_t bytes) override {
        if (!city_parts::Filled(address) || !city_parts::Filled(address + bytes - 1)) return false;
        std::memcpy(to, HostPtr(address), bytes);
        return true;
    }
    bool Write(uint32_t address, const void* from, uint32_t bytes) override {
        if (!city_parts::Filled(address) || !city_parts::Filled(address + bytes - 1)) return false;
        std::memcpy(HostPtr(address), from, bytes);
        return true;
    }

    modding::View seen;
    std::optional<modding::View> asked;

private:
    struct Known {
        uint32_t at;  // the racer, or the car of traffic
        uint32_t id;
        Vec3 place;
    };
    const Known* Find(const Car& car) const {
        const auto it = std::ranges::find(known_, car.id, &Known::id);
        return it == known_.end() ? nullptr : &*it;
    }
    void Add(uint32_t at, const Pose& pose, Car car);
    bool MakeRoom(uint32_t model, const Vec3& place);

    std::vector<Car> cars_;
    std::vector<Known> known_, before_;
    uint32_t last_id_ = 0;
};

// the same id for as long as the same car is at an address: a slot of traffic gets another car somewhere else
void Game::Add(uint32_t at, const Pose& pose, Car car) {
    constexpr float kElsewhere = 40;  // metres in a turn
    car.across = pose.right, car.up = pose.up, car.ahead = Away(pose.back), car.place = pose.pos;
    if (!net_motion::Finite(car.place) || !net_motion::Finite(car.across)) return;
    const auto was = std::ranges::find(before_, at, &Known::at);
    const bool same =
        was != before_.end() &&
        (car.kind != Car::kTraffic || net_motion::DistanceSquared(was->place, car.place) < kElsewhere * kElsewhere);
    car.id = same ? was->id : ++last_id_;
    known_.push_back({at, car.id, car.place});
    cars_.push_back(car);
}

void Game::Look() {
    before_.swap(known_);
    known_.clear();
    cars_.clear();
    if (stage != net_session::kCityStage) return;
    const std::vector<race_cars::Car> drawn = race_cars::List();
    const auto racer = [&](uint32_t at, Car::Kind kind) {
        const Parts parts = PartsOf(at);
        if (!parts.body) return;
        Car car{.kind = kind, .low = {-0.95f, 0.1f, -2.3f}, .high = {0.95f, 1.4f, 2.3f}};
        if (parts.motion) {
            car.velocity = net_session::ReadVec(parts.motion + kVelocity);
            car.spin = net_session::ReadVec(parts.motion + kSpin);
        }
        for (const race_cars::Car& d : drawn)
            if (R32(d.drawing + kDrawingsCar) == parts.car) car.low = d.low, car.high = d.high;
        Add(at, net_session::ReadPose(parts.body + kMatrix), car);
    };
    const uint32_t local = net_session::LocalPlayer();
    if (local) racer(local, Car::kPlayer);
    for (uint32_t i = 0; i < net_session::kSlots; i++)
        if (const uint32_t other = net_session::Player(i); other && other != local) racer(other, Car::kOther);
    for (uint32_t i = 0; i < net_session::RivalCount(); i++)
        racer(net_session::Rival(i) + net_session::kRivalRacer, Car::kRival);
    const uint32_t manager = traffic_cars::Manager();
    for (uint32_t i = 0; manager && i < traffic_cars::Slots(manager); i++) {
        const uint32_t at = traffic_cars::CarAt(manager, i);
        if (!traffic_cars::There(at)) continue;
        constexpr uint32_t kReach = 0x270;  // of its model: metres from its middle to its ends
        const float along = std::clamp(GF(R32(at + traffic_cars::kModel) + kReach) * 0.92f, 1.0f, 12.0f);
        Car car{.kind = Car::kTraffic, .low = {-0.95f, 0.2f, -along}, .high = {0.95f, 1.45f, along}};
        const net_motion::Sample now = traffic_cars::Standing(at);
        car.velocity = now.vel, car.spin = now.spin;
        if (!R32(at + traffic_cars::kHit))
            car.velocity = net_session::ReadVec(at + traffic_cars::kAhead) * GF(at + traffic_cars::kSpeed);
        Add(at, net_session::ReadPose(at + traffic_cars::kPlace), car);
    }
}

void Game::SetVelocity(const Car& car, const Vec3& velocity, const Vec3& spin) {
    const Known* known = Find(car);
    if (!known) return;
    for (Car& c : cars_)
        if (c.id == car.id) c.velocity = velocity, c.spin = spin;
    if (car.kind == Car::kTraffic) {
        if (!R32(known->at + traffic_cars::kHit)) ThisCall(*ctx, traffic_cars::kThrow, known->at, {});
        const uint32_t body = R32(known->at + traffic_cars::kHit);
        if (!body) return;
        net_motion::Sample now = traffic_cars::Standing(known->at);
        now.vel = velocity, now.spin = spin;
        return traffic_cars::PutBody(*ctx, body, now);
    }
    // others' cars go by what comes of them
    if (car.kind == Car::kOther || (car.kind == Car::kRival && !net_cars::DrivenHere())) return;
    const uint32_t motion = PartsOf(known->at).motion;
    if (!motion) return;
    GuestMatrix vectors(*ctx, {.right = velocity, .up = spin});
    ThisCall(*ctx, traffic_cars::kSetVelocity, motion, {vectors.Address()});
    ThisCall(*ctx, traffic_cars::kSetSpin, motion, {vectors.Address() + 12});
}

void Game::Put(const Car& car, const Vec3& place, const Vec3& ahead, const Vec3& up) {
    const Known* known = Find(car);
    if (!known || car.kind == Car::kOther) return;
    const auto unit = [](const Vec3& v, const Vec3& other) {
        const float length = std::sqrt(Dot(v, v));
        return length > 1e-4f ? v * (1 / length) : other;
    };
    const auto cross = [](const Vec3& a, const Vec3& b) {
        return Vec3{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    };
    Pose pose;
    pose.back = Away(unit(ahead, {0, 0, 1}));
    pose.right = unit(cross(up, pose.back), {1, 0, 0});
    pose.up = cross(pose.back, pose.right);
    pose.pos = place;
    for (Known& k : known_)
        if (k.id == car.id) k.place = place;  // it is still the same one there
    for (Car& c : cars_)
        if (c.id == car.id) c.place = place, c.ahead = Away(pose.back), c.up = pose.up, c.across = pose.right;
    if (car.kind == Car::kTraffic) {
        if (!R32(known->at + traffic_cars::kHit)) ThisCall(*ctx, traffic_cars::kThrow, known->at, {});
        const uint32_t body = R32(known->at + traffic_cars::kHit);
        if (!body) return;
        net_motion::Sample now = traffic_cars::Standing(known->at);
        now.pos = place, now.turn = Turn(pose);
        return traffic_cars::PutBody(*ctx, body, now);
    }
    const Parts parts = PartsOf(known->at);
    if (!parts.collider) return;
    GuestMatrix matrix(*ctx, pose);
    ThisCall(*ctx, traffic_cars::kPutCollider, parts.collider, {matrix.Address()});
}

// the one of a model that is farthest from a place goes, if nobody there sees it
bool Game::MakeRoom(uint32_t model, const Vec3& place) {
    constexpr float kOutOfSight = 90;
    const Car* farthest = nullptr;
    float most = kOutOfSight * kOutOfSight;
    for (const Car& c : cars_) {
        const Known* known = c.kind == Car::kTraffic ? Find(c) : nullptr;
        if (!known || traffic_cars::ModelOf(traffic_cars::Manager(), known->at) != int(model)) continue;
        const Vec3 to = c.place - place;
        if (Dot(to, to) > most) farthest = &c, most = Dot(to, to);
    }
    return farthest && Remove(*farthest);
}

std::optional<uint32_t> Game::Spawn(std::optional<uint32_t> model, const Vec3& place, const Vec3& ahead) {
    const uint32_t manager = traffic_cars::Manager();
    if (!manager || stage != net_session::kCityStage) return {};
    const uint32_t models = Models(), colour = uint32_t(last_id_) & 7;
    const auto make = [&](uint32_t which) { return traffic_cars::Make(*ctx, manager, 0xFFFFFFFF, which, 0, colour); };
    int slot = -1;
    // each model has so many cars and no more: any other will do when none was asked for
    if (model) {
        slot = make(*model);
        if (slot < 0 && MakeRoom(*model, place)) slot = make(*model);
    } else {
        const uint32_t first = models ? uint32_t(std::rand()) % models : 0;
        for (uint32_t i = 0; i < models && slot < 0; i++) slot = make((first + i) % models);
    }
    if (slot < 0) return {};
    const uint32_t at = traffic_cars::CarAt(manager, uint32_t(slot));
    Add(at, net_session::ReadPose(at + traffic_cars::kPlace),
        {.kind = Car::kTraffic, .low = {-0.95f, 0.2f, -2.2f}, .high = {0.95f, 1.45f, 2.2f}});
    if (cars_.empty()) return {};
    const Car car = cars_.back();
    Put(car, place + Vec3{0, 0.6f, 0}, ahead, {0, 1, 0});
    return car.id;
}

Game g_game;

}  // namespace

namespace mod_world {

void Tick(X86Context& ctx, uint32_t stage) {
    g_game.ctx = &ctx;
    g_game.stage = stage;
    frame_rate::g_pace = 1;
    if (!modding::Any()) return;
    g_game.Look();
    modding::Turn(g_game);
    static float last = 0;
    const float now = weather::Seconds(), seconds = now - last;
    last = now;
    if (stage == net_session::kCityStage && seconds > 0 && seconds < 0.2f) mod_solids::Step(g_game, seconds);
    if (stage != net_session::kCityStage) mod_solids::Forget();
}

std::optional<std::array<scene::Vec3, 4>> Camera() {
    if (!g_game.asked) return {};
    const modding::View& v = *g_game.asked;
    return {{v.across, v.up, Away(v.ahead), v.place}};
}

void Seen(const scene::Camera& camera) {
    g_game.seen = {camera.place, camera.right, camera.up, Away(camera.back), camera.wide, camera.high};
}

}  // namespace mod_world
