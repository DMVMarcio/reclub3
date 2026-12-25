#include "menu/options_rows.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <span>

#include "app/app.h"
#include "app/panel.h"
#include "common/draw_distance.h"
#include "common/effects.h"
#include "common/hud.h"
#include "common/language.h"
#include "common/picture_shape.h"
#include "common/ray_tracing.h"
#include "common/upscaling.h"
#include "input/keyboard.h"
#include "input/typing.h"
#include "menu/menu_text.h"

using menu_text::Translate;

namespace options_rows {

namespace {

enum class PageId { First, Video, Graphics, Light, Effects, Display, General };
PageId g_page = PageId::First;
enum FirstRow : size_t {
    kVideo,
    kGraphics,
    kLight,
    kEffects,
    kDisplay,
    kControls,
    kGeneral
};  // where the player comes back to
size_t g_selected = 0;
// what could run when the rows were made
uint32_t g_upscaling = 0;
bool g_rays = false;

struct Entry {
    Row row;
    std::function<void(int step)> step;
    std::function<Then()> pick;
};

struct LanguageName {
    uint32_t id;
    const char16_t* name;  // in the language itself
};
const LanguageName kLanguages[] = {{language::English, u"English"},  {language::Spanish, u"Español"},
                                   {language::French, u"Français"},  {language::German, u"Deutsch"},
                                   {language::Italian, u"Italiano"}, {language::Portuguese, u"Português (Brasil)"}};

int LanguageIndex() {
    auto at = std::find_if(std::begin(kLanguages), std::end(kLanguages),
                           [](const LanguageName& l) { return l.id == language::g_setting; });
    return at == std::end(kLanguages) ? 0 : int(at - std::begin(kLanguages));
}

Entry LanguageEntry() {
    std::u16string text = Translate("LANGUAGE") + u": " + kLanguages[LanguageIndex()].name;
    if (kLanguages[LanguageIndex()].id != language::Get()) text += u" (" + Translate("RESTART") + u")";
    return {{text, false},
            [](int step) {
                language::g_setting =
                    kLanguages[app::panel::Wrap(LanguageIndex(), step, int(std::size(kLanguages)))].id;
                app::Save();
            },
            nullptr};
}

Entry SteeringEntry() {
    std::u16string value = Translate(keyboard::GradualSteering() ? "GRADUAL" : "IMMEDIATE");
    return {{Translate("KEY STEERING") + u": " + value, false},
            [](int) {
                keyboard::SetGradualSteering(!keyboard::GradualSteering());
                app::Save();
            },
            nullptr};
}

Entry UltrawideEntry() {
    std::u16string text = Translate("ULTRAWIDE") + u": " + Translate(picture_shape::g_ultrawide ? "ON" : "OFF");
    if (picture_shape::Changed()) text += u" (" + Translate("RESTART") + u")";
    return {{text, false},
            [](int) {
                picture_shape::g_ultrawide = !picture_shape::g_ultrawide;
                app::Save();
            },
            nullptr};
}

// a percentage among those to choose from
Entry PercentEntry(const char* label, uint32_t& percent, std::span<const uint32_t> choices) {
    return {{Translate(label) + u": " + Translate(std::to_string(percent) + "%"), false},
            [&percent, choices](int step) {
                int at = int(std::ranges::lower_bound(choices, percent) - choices.begin());
                percent = choices[size_t(app::panel::Wrap(at, step, int(choices.size())))];
                app::Save();
            },
            nullptr};
}

// "FSR 3" when the renderer or the graphics card in use does not have it is left out, not shown and refused
Entry UpscalingEntry() {
    constexpr const char* kNames[] = {"OFF", "FSR 1", "FSR 3", "DLSS"};
    return {{Translate("UPSCALING") + u": " + Translate(kNames[upscaling::Usable()]), false},
            [](int step) {
                using namespace upscaling;
                uint32_t at = Usable();
                do at = uint32_t(app::panel::Wrap(int(at), step, int(kMethods)));
                while (!g_available[at]);
                g_method = at;
                app::Save();
            },
            nullptr};
}

Entry UpscalingQualityEntry() {
    using namespace upscaling;
    uint32_t at = std::min(g_quality, uint32_t(std::size(kQualities)) - 1);
    return {{Translate("UPSCALING QUALITY") + u": " + Translate(kQualities[at]), false},
            [at](int step) {
                g_quality = uint32_t(app::panel::Wrap(int(at), step, int(std::size(kQualities))));
                app::Save();
            },
            nullptr};
}

// one that is on or off, and changes at once
Entry SwitchEntry(const char* label, bool& on, const char* yes = "ON", const char* no = "OFF") {
    return {{Translate(label) + u": " + Translate(on ? yes : no), false},
            [&on](int) {
                on = !on;
                app::Save();
            },
            nullptr};
}

void AddEffects(std::vector<Entry>& out) {
    out.push_back(SwitchEntry("GLOW", effects::g_glow));
    out.push_back(SwitchEntry("SPEED BLUR", effects::g_speed_blur));
    out.push_back(SwitchEntry("LIGHT TRAILS", effects::g_light_trails));
    out.push_back(SwitchEntry("LIGHT GLOWS", effects::g_light_glows));
    out.push_back(SwitchEntry("SUN GLARE", effects::g_sun_glare));
    out.push_back(SwitchEntry("ROAD REFLECTIONS", effects::g_road_reflections));
    out.push_back(SwitchEntry("CAR REFLECTIONS", effects::g_car_reflections));
    out.push_back(SwitchEntry("HEADLIGHTS", effects::g_headlights));
    out.push_back(SwitchEntry("HAZE", effects::g_haze));
    out.push_back(SwitchEntry("SMOKE AND SPARKS", effects::g_particles));
    out.push_back(SwitchEntry("RAIN", effects::g_rain));
    out.push_back(SwitchEntry("TRAFFIC SHADOWS", effects::g_shadows));
}

Entry PageEntry(const char* title, PageId page) {
    return {{Translate(title), true}, nullptr, [page] {
                g_page = page;
                g_selected = 0;
                return Then::NewPage;
            }};
}

// rows of the F10 panel, by their labels there
void AddPanelRows(std::vector<Entry>& out, std::initializer_list<const char*> labels) {
    std::vector<app::panel::MenuRow> all = app::panel::SettingsRows();
    for (const char* label : labels) {
        auto row = std::find_if(all.begin(), all.end(), [&](const auto& r) { return r.label == label; });
        if (row == all.end()) continue;
        // "1: 1920x1080 (PRIMARY)", "100% (1280x768)": the list has no room for what the panel adds in brackets
        std::u16string value = Translate(row->value.substr(0, row->value.find(" (")));
        out.push_back({{Translate(label) + u": " + value, false},
                       [label = row->label](int step) { app::panel::StepSettingsRow(label, step); },
                       nullptr});
    }
}

std::vector<Entry> Entries() {
    std::vector<Entry> out;
    switch (g_page) {
        case PageId::First:
            out.push_back(PageEntry("VIDEO SETTINGS", PageId::Video));
            out.push_back(PageEntry("GRAPHICS", PageId::Graphics));
            out.push_back(PageEntry("LIGHTING", PageId::Light));
            out.push_back(PageEntry("EFFECTS", PageId::Effects));
            out.push_back(PageEntry("RACE DISPLAY", PageId::Display));
            out.push_back({{Translate("CONTROLS"), true}, nullptr, [] {
                               g_selected = kControls;
                               return Then::Controls;
                           }});
            out.push_back(PageEntry("GENERAL", PageId::General));
            break;
        case PageId::Video:
            // a list shows twelve rows; past them it scrolls, and its arrow covers the first one's text
            AddPanelRows(out,
                         {"MONITOR", "DISPLAY MODE", "RESOLUTION", "VERTICAL SYNC", "MAX FRAME RATE", "HDR OUTPUT"});
            out.push_back(UltrawideEntry());
            out.push_back(SwitchEntry("FILL WINDOW", picture_shape::g_fill));
            break;
        case PageId::Graphics:
            AddPanelRows(out, {"RENDER RESOLUTION", "MSAA", "ANISOTROPIC FILTERING", "TEXTURE REPLACEMENT",
                               "COLOUR BLIND MODE", "RENDERER"});
            out.push_back(UpscalingEntry());
            if (upscaling::Usable() != upscaling::kOff) out.push_back(UpscalingQualityEntry());
            out.push_back(PercentEntry("DRAW DISTANCE", draw_distance::g_percent, draw_distance::kChoices));
            break;
        case PageId::Light:
            out.push_back(SwitchEntry("SOFT CAR SHADOW", effects::g_car_shadows));
            out.push_back(SwitchEntry("AMBIENT OCCLUSION", effects::g_ambient_occlusion));
            out.push_back(SwitchEntry("SHARP REFLECTIONS", effects::g_sharp_reflections));
            out.push_back(SwitchEntry("SOFT CAR REFLECTIONS", effects::g_soft_car_reflections));
            out.push_back(SwitchEntry("DYNAMIC LIGHTS", effects::g_city_lights));
            out.push_back(SwitchEntry("HEADLIGHT SHADOWS", effects::g_headlight_shadows));
            out.push_back(SwitchEntry("LAMP SHADOWS", effects::g_lamp_shadows));
            out.push_back(SwitchEntry("DISTANCE FOG", effects::g_distance_fog));
            if (ray_tracing::g_available) {  // with these the page is full
                out.push_back(SwitchEntry("RAY TRACED SHADOWS", ray_tracing::g_shadows));
                out.push_back(SwitchEntry("RAY TRACED OCCLUSION", ray_tracing::g_occlusion));
                out.push_back(SwitchEntry("RAY TRACED ROAD", ray_tracing::g_road_reflections));
                out.push_back(SwitchEntry("RAY TRACED CARS", ray_tracing::g_car_reflections));
            }
            break;
        case PageId::Effects:
            AddEffects(out);  // twelve: the page is full
            break;
        case PageId::Display:
            out.push_back(SwitchEntry("SPEED UNIT", hud::g_kmh, "KM/H", "MPH"));
            out.push_back(SwitchEntry("KEEP SHAPE", hud::g_keep_shape));
            out.push_back(SwitchEntry("SHARP DISPLAY", hud::g_sharp));
            out.push_back(PercentEntry("DISPLAY SIZE", hud::g_size, hud::kSizes));
            out.push_back(PercentEntry("DISPLAY MARGIN", hud::g_margin, hud::kMargins));
            out.push_back(SwitchEntry("MAP ALIGNED", hud::g_map_aligned));
            out.push_back(SwitchEntry("GAUGES", hud::g_gauges));
            out.push_back(SwitchEntry("TIME AND POSITION", hud::g_race_info));
            out.push_back(SwitchEntry("NOTICE AT EDGE", hud::g_notice_at_edge));
            break;
        case PageId::General:
            AddPanelRows(out, {"AUDIO MODE", "PAUSE ON FOCUS LOSS"});
            out.push_back(SteeringEntry());
            out.push_back(SwitchEntry("KEYBOARD TYPING", typing::g_enabled));
            out.push_back(LanguageEntry());
            break;
    }
    return out;
}

}  // namespace

void Open() {
    g_page = PageId::First;
    g_selected = 0;
}

std::u16string Title() {
    switch (g_page) {
        case PageId::Video:
            return Translate("VIDEO SETTINGS");
        case PageId::Graphics:
            return Translate("GRAPHICS");
        case PageId::Light:
            return Translate("LIGHTING");
        case PageId::Effects:
            return Translate("EFFECTS");
        case PageId::Display:
            return Translate("RACE DISPLAY");
        case PageId::General:
            return Translate("GENERAL");
        default:
            return Translate("PC OPTIONS");
    }
}

std::vector<Row> Rows() {
    g_upscaling = upscaling::Usable();
    g_rays = ray_tracing::g_available;
    std::vector<Row> out;
    for (const Entry& e : Entries()) out.push_back(e.row);
    return out;
}

// a new renderer starts some frames after it is chosen, and only then it is known what it can run
bool Stale() { return g_upscaling != upscaling::Usable() || g_rays != ray_tracing::g_available; }

Then Pick(size_t row) {
    std::vector<Entry> entries = Entries();
    return row < entries.size() && entries[row].pick ? entries[row].pick() : Then::Stay;
}

void Step(size_t row, int step) {
    std::vector<Entry> entries = Entries();
    if (row < entries.size() && entries[row].step) entries[row].step(step);
}

bool Back() {
    if (g_page == PageId::First) return false;
    switch (g_page) {
        case PageId::Video:
            g_selected = kVideo;
            break;
        case PageId::Graphics:
            g_selected = kGraphics;
            break;
        case PageId::Light:
            g_selected = kLight;
            break;
        case PageId::Effects:
            g_selected = kEffects;
            break;
        case PageId::Display:
            g_selected = kDisplay;
            break;
        default:
            g_selected = kGeneral;
    }
    g_page = PageId::First;
    return true;
}

size_t Selected() { return g_selected; }

}  // namespace options_rows
