#include "common/stance.h"

#include <toml++/toml.hpp>

#include <algorithm>
#include <fstream>
#include <mutex>
#include <unordered_map>

#include "app/app.h"

namespace stance {
namespace {

std::mutex g_lock;
std::unordered_map<std::string, Tuning> g_map;
std::string g_current_key = "default";
bool g_current_is_car = true;

std::filesystem::path FilePath() { return app::ExeDir() / L"stance.toml"; }

Tuning Clamp(Tuning t) {
    t.camber_front = std::clamp(t.camber_front, -15.0f, 5.0f);
    t.camber_rear = std::clamp(t.camber_rear, -15.0f, 5.0f);
    t.spacing_front = std::clamp(t.spacing_front, -8.0f, 15.0f);
    t.spacing_rear = std::clamp(t.spacing_rear, -8.0f, 15.0f);
    return t;
}

}  // namespace

void Load() {
    std::lock_guard lock(g_lock);
    g_map.clear();
    std::error_code ec;
    const auto path = FilePath();
    if (!std::filesystem::exists(path, ec)) return;
    try {
        std::ifstream file(path);  // by the path itself, whose folder may have any name
        toml::table root = toml::parse(file);
        for (const auto& [k, node] : root) {
            const auto* t = node.as_table();
            if (!t) continue;
            Tuning v;
            v.camber_front = float((*t)["camber_front"].value_or(0.0));
            v.camber_rear = float((*t)["camber_rear"].value_or(0.0));
            v.spacing_front = float((*t)["spacing_front"].value_or(0.0));
            v.spacing_rear = float((*t)["spacing_rear"].value_or(0.0));
            v.link_axles = (*t)["link_axles"].value_or(false);
            g_map[std::string(k.str())] = Clamp(v);
        }
    } catch (...) {}
}

void Save() {
    std::lock_guard lock(g_lock);
    toml::table root;
    for (const auto& [k, v] : g_map) {
        if (!v.Active()) continue;
        toml::table t;
        t.insert("camber_front", double(v.camber_front));
        t.insert("camber_rear", double(v.camber_rear));
        t.insert("spacing_front", double(v.spacing_front));
        t.insert("spacing_rear", double(v.spacing_rear));
        if (v.link_axles) t.insert("link_axles", true);
        root.insert(k, std::move(t));
    }
    std::ofstream out(FilePath());
    if (out) out << root << "\n";
}

void SetCurrentVehicle(const std::string& key) {
    std::lock_guard lock(g_lock);
    if (!key.empty()) g_current_key = key;
}

std::string CurrentVehicle() {
    std::lock_guard lock(g_lock);
    return g_current_key;
}

void SetCurrentIsCar(bool is_car) {
    std::lock_guard lock(g_lock);
    g_current_is_car = is_car;
}

bool CurrentIsCar() {
    std::lock_guard lock(g_lock);
    return g_current_is_car;
}

Tuning Get(const std::string& key) {
    std::lock_guard lock(g_lock);
    auto it = g_map.find(key);
    return it == g_map.end() ? Tuning{} : it->second;
}

Tuning Current() {
    std::lock_guard lock(g_lock);
    auto it = g_map.find(g_current_key);
    return it == g_map.end() ? Tuning{} : it->second;
}

void SetCurrent(const Tuning& tuning, bool persist) {
    {
        std::lock_guard lock(g_lock);
        const Tuning clamped = Clamp(tuning);
        if (clamped.Active())
            g_map[g_current_key] = clamped;
        else
            g_map.erase(g_current_key);
    }
    if (persist) Save();
}

void ResetCurrent() {
    {
        std::lock_guard lock(g_lock);
        g_map.erase(g_current_key);
    }
    Save();
}

}  // namespace stance
