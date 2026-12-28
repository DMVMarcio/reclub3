#pragma once
#include <cstdint>
#include <string>

// Per-vehicle wheel stance settings (camber angle in degrees, lateral spacing in centimetres).
// Persisted in stance.toml beside the executable and applied live in both Garage and City/Race.
namespace stance {

struct Tuning {
    float camber_front = 0.0f;   // degrees, -15..+5 (negative = top of wheel tilted inward)
    float camber_rear = 0.0f;    // degrees, -15..+5
    float spacing_front = 0.0f;  // cm, -8..+15 (positive = wider track)
    float spacing_rear = 0.0f;   // cm, -8..+15
    bool link_axles = false;     // UI convenience: mirror front changes to rear

    bool Active() const {
        return camber_front != 0.0f || camber_rear != 0.0f || spacing_front != 0.0f || spacing_rear != 0.0f;
    }
};

void Load();
void Save();

// Current active vehicle key (e.g. "vp_skyline_02") and whether it is a 4-wheeled car (false for motorcycles).
void SetCurrentVehicle(const std::string& key);
std::string CurrentVehicle();
void SetCurrentIsCar(bool is_car);
bool CurrentIsCar();

Tuning Get(const std::string& key);
Tuning Current();
void SetCurrent(const Tuning& tuning, bool persist = true);
void ResetCurrent();

}  // namespace stance
