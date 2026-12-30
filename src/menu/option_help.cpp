#include "menu/option_help.h"

#include "common/language.h"
#include "menu/menu_text.h"

namespace option_help {

namespace {

using Text = const char * [language::kColumns];

struct Row {
    const char* label;
    int cost;
    Text text;
};
constexpr Row kHelp[] = {
#include "menu/option_help.inc"
};

// in the order of option_list::Page
constexpr Text kPages[] = {
    {"Screen", "Pantalla", "Écran", "Bild", "Schermo", "Tela"},             // Video
    {"Quality", "Calidad", "Qualité", "Qualität", "Qualità", "Qualidade"},  // Graphics
    {"Light and shadow", "Luces y sombras", "Lumières et ombres", "Licht und Schatten", "Luci e ombre",
     "Luzes e sombras"},  // Light
    {"Light and colour", "Luz y color", "Lumière et couleur", "Licht und Farbe", "Luce e colore",
     "Luz e cor"},                                                                              // Colour
    {"Street", "Calle", "Rue", "Straße", "Strada", "Rua"},                                      // Surfaces
    {"Ray tracing", "Ray tracing", "Ray tracing", "Raytracing", "Ray tracing", "Ray tracing"},  // Rays
    {"Effects", "Efectos", "Effets", "Effekte", "Effetti", "Efeitos"},                          // Effects
    {"Weather", "Clima", "Météo", "Wetter", "Meteo", "Clima"},                                  // Weather
    {"Lens & camera", "Lente y cámara", "Objectif, caméra", "Linse & Kamera", "Obiettivo", "Lente e câmera"},  // Lens
    {"Race display", "Indicadores", "Affichage", "Anzeige", "Indicatori", "HUD da corrida"},         // Display
    {"Sound", "Sonido", "Son", "Ton", "Audio", "Som"},                                               // Sound
    {"General", "General", "Général", "Allgemein", "Generale", "Geral"},                             // General
    {"Multiplayer", "Multijugador", "Multijoueur", "Mehrspieler", "Multigiocatore", "Multiplayer"},  // Multiplayer
    {"Tools", "Herramientas", "Outils", "Werkzeuge", "Strumenti", "Ferramentas"},                    // Tools
};

constexpr Text kCostTitle = {"Performance impact",          "Impacto en el rendimiento", "Impact sur les performances",
                             "Auswirkung auf die Leistung", "Impatto sulle prestazioni", "Impacto no desempenho"};
constexpr Text kCostNames[kCosts] = {{"None", "Ninguno", "Aucun", "Keine", "Nessuno", "Nenhum"},
                                     {"Low", "Bajo", "Faible", "Gering", "Basso", "Baixo"},
                                     {"Medium", "Medio", "Moyen", "Mittel", "Medio", "Médio"},
                                     {"High", "Alto", "Élevé", "Hoch", "Alto", "Alto"}};

}  // namespace

Help About(const std::string& label) {
    for (const Row& row : kHelp)
        if (label == row.label) return {row.cost, row.text[menu_text::Column()]};
    return {-1, ""};
}

const char* PageName(option_list::Page page) { return kPages[size_t(page)][menu_text::Column()]; }

const char* CostTitle() { return kCostTitle[menu_text::Column()]; }
const char* CostName(int cost) { return kCostNames[cost][menu_text::Column()]; }

}  // namespace option_help
