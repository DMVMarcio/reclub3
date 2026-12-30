#include "launcher/own_profiles.h"

#include <algorithm>
#include <string_view>
#include <toml++/toml.hpp>

#include "app/app.h"
#include "launcher/comparison.h"

namespace launcher::own_profiles {

namespace {

constexpr const char *kTable = "profile", *kActive = "active_profile";

std::vector<Own> g_all;
int g_active = -1;

struct Field {
    const char* key;
    bool* flag;
    uint32_t* value;
};

// what belongs to the computer or to the player, whatever the profile, stays out
bool Shared(std::string_view key) {
    return key.starts_with("launcher") || key == "hdr_peak_nits" || key == "hdr_white_nits" || key == "language" ||
           key == "keyboard_typing";
}

std::vector<Field> Fields() {
    app::Settings& s = app::Get();
    std::vector<Field> out = {{"vsync", &s.vsync, nullptr},
                              {"hdr_output", &s.hdr_output, nullptr},
                              {"custom_textures", &s.custom_textures, nullptr},
                              {"fps_cap", nullptr, &s.fps_cap},
                              {"render_percent", nullptr, &s.render_percent},
                              {"msaa", nullptr, &s.msaa},
                              {"anisotropic_filtering", nullptr, &s.aniso}};
    for (const app::Option& o : app::kGame.options)
        if (!Shared(o.key)) out.push_back({o.key, o.flag, o.value});
    return out;
}
constexpr const char* kRenderer = "renderer";

// Before there were own profiles the last settings made by hand were packed into three numbers
void ReadPacked(const toml::table& t) {
    uint32_t flags = t["custom_profile_flags"].value_or(0u), picture = t["custom_profile_picture"].value_or(0u),
             rest = t["custom_profile_rest"].value_or(0u);
    if (!(flags >> 31)) return;
    constexpr const char* kFlags[] = {"effect_glow",
                                      "effect_speed_blur",
                                      "effect_light_trails",
                                      "effect_light_glows",
                                      "effect_sun_glare",
                                      "effect_road_reflections",
                                      "effect_car_reflections",
                                      "effect_headlights",
                                      "effect_haze",
                                      "effect_particles",
                                      "effect_rain",
                                      "effect_shadows",
                                      "effect_car_shadows",
                                      "effect_soft_car_reflections",
                                      "effect_distance_fog",
                                      "effect_ambient_occlusion",
                                      "effect_sharp_reflections",
                                      "effect_city_lights",
                                      "effect_headlight_shadows",
                                      "effect_lamp_shadows",
                                      "ray_shadows",
                                      "ray_occlusion",
                                      "ray_road_reflections",
                                      "ray_car_reflections",
                                      "free_camera"};
    constexpr const char* kScreen[] = {"display_keep_shape", "display_sharp", "notice_at_edge",
                                       "map_aligned",        "ultrawide",     "fill_window"};
    Own own{.name = "", .automatic = true};
    for (size_t i = 0; i < std::size(kFlags); i++) own.values[kFlags[i]] = flags >> i & 1;
    for (size_t i = 0; i < std::size(kScreen); i++) own.values[kScreen[i]] = rest >> (24 + i) & 1;
    own.values["msaa"] = picture & 0xFF;
    own.values["anisotropic_filtering"] = picture >> 8 & 0xFF;
    own.values["render_percent"] = picture >> 16;
    own.values["draw_distance"] = rest & 0xFFF;
    own.values["upscaling"] = rest >> 12 & 0xF;
    own.values["upscaling_quality"] = rest >> 16 & 0xF;
    own.values[kRenderer] = rest >> 20 & 0xF;
    own.values["console_frame_rate"] = rest >> 30 & 1;
    g_all.push_back(std::move(own));
}

}  // namespace

std::vector<Own>& All() { return g_all; }
int Active() { return g_active >= 0 && g_active < int(g_all.size()) ? g_active : -1; }
void SetActive(int own) { g_active = own; }

Values Current() { return comparison::On() ? comparison::Players() : Shown(); }

Values Shown() {
    Values out;
    for (const Field& f : Fields()) out[f.key] = f.flag ? uint32_t(*f.flag) : *f.value;
    out[kRenderer] = uint32_t(app::Get().renderer);
    return out;
}

void Apply(const Values& values) {
    for (const Field& f : Fields()) {
        auto found = values.find(f.key);
        if (found == values.end()) continue;
        if (f.flag)
            *f.flag = found->second != 0;
        else
            *f.value = found->second;
    }
    if (auto found = values.find(kRenderer); found != values.end() && found->second <= uint32_t(app::Renderer::Vulkan))
        app::Get().renderer = app::Renderer(found->second);
}

void Load(const void* settings) {
    const auto& t = *static_cast<const toml::table*>(settings);
    g_all.clear();
    g_active = int(t[kActive].value_or(int64_t(-1)));
    const toml::array* tables = t[kTable].as_array();
    if (!tables) return ReadPacked(t);
    for (const toml::node& node : *tables) {
        const toml::table* one = node.as_table();
        if (!one) continue;
        Own own{.name = (*one)["name"].value_or(std::string()),
                .color = std::min((*one)["color"].value_or(0u), kColors - 1),
                .automatic = (*one)["automatic"].value_or(false)};
        if (const toml::table* values = (*one)["settings"].as_table())
            for (const auto& [key, value] : *values)
                if (auto number = value.value<uint32_t>()) own.values[std::string(key.str())] = *number;
        g_all.push_back(std::move(own));
    }
}

void Save(void* settings) {
    auto& t = *static_cast<toml::table*>(settings);
    const Values current = Current();
    if (int active = Active(); active >= 0) g_all[size_t(active)].values = current;
    if (comparison::On()) {
        for (const Field& f : Fields()) {
            if (f.flag)
                t.insert_or_assign(f.key, current.at(f.key) != 0);
            else
                t.insert_or_assign(f.key, int64_t(current.at(f.key)));
        }
    }
    toml::array tables;
    for (const Own& own : g_all) {
        toml::table values;
        for (const auto& [key, value] : own.values) values.insert_or_assign(key, int64_t(value));
        values.is_inline(true);
        tables.push_back(toml::table{
            {"name", own.name}, {"color", int64_t(own.color)}, {"automatic", own.automatic}, {"settings", values}});
    }
    t.insert_or_assign(kActive, int64_t(Active()));
    t.insert_or_assign(kTable, tables);
}

}  // namespace launcher::own_profiles
