// Localization of the port's rows in the Options menu
#include "game/options_text.h"

#include <iterator>

#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kLanguage = 0x507E30;  // index into the string tables, in the order below
// the tables have Japanese too, which this executable never picks
enum Language { English, Spanish, French, German, Italian, kLanguages };

struct Word {
    const char* panel;
    const char16_t* text[kLanguages];
};

const Word kWords[] = {
    {"PAGE", {u"Page", u"Página", u"Page", u"Seite", u"Pagina"}},
    {"DISPLAY", {u"Display", u"Pantalla", u"Affichage", u"Anzeige", u"Schermo"}},
    {"GRAPHICS", {u"Graphics", u"Gráficos", u"Graphismes", u"Grafik", u"Grafica"}},
    {"GENERAL", {u"General", u"General", u"Général", u"Allgemein", u"Generale"}},
    {"MONITOR", {u"Monitor", u"Monitor", u"Écran", u"Monitor", u"Monitor"}},
    {"DISPLAY MODE", {u"Mode", u"Modo", u"Mode", u"Modus", u"Modalità"}},
    {"RESOLUTION", {u"Resolution", u"Resolución", u"Résolution", u"Auflösung", u"Risoluzione"}},
    {"RENDER RESOLUTION", {u"Render", u"Render", u"Rendu", u"Rendern", u"Rendering"}},
    {"VERTICAL SYNC", {u"V-Sync", u"V-Sync", u"V-Sync", u"V-Sync", u"V-Sync"}},
    {"MAX FRAME RATE", {u"Max FPS", u"FPS máx.", u"FPS max.", u"Max. FPS", u"FPS max."}},
    {"HDR OUTPUT", {u"HDR", u"HDR", u"HDR", u"HDR", u"HDR"}},
    {"COLOUR BLIND MODE", {u"Colour Blind", u"Daltonismo", u"Daltonisme", u"Farbenblind", u"Daltonismo"}},
    {"RENDERER", {u"Renderer", u"Motor", u"Moteur", u"Renderer", u"Motore"}},
    {"MSAA", {u"MSAA", u"MSAA", u"MSAA", u"MSAA", u"MSAA"}},
    {"ANISOTROPIC FILTERING", {u"Anisotropic", u"Anisotrópico", u"Anisotrope", u"Anisotrop", u"Anisotropico"}},
    {"TEXTURE REPLACEMENT", {u"Custom Textures", u"Texturas", u"Textures", u"Eigene Texturen", u"Texture"}},
    {"PAUSE ON FOCUS LOSS",
     {u"Pause in Background", u"Pausa en segundo plano", u"Pause en arrière-plan", u"Pause im Hintergrund",
      u"Pausa in background"}},
    {"AUDIO MODE", {u"Audio", u"Sonido", u"Audio", u"Audio", u"Audio"}},
    {"ON", {u"On", u"Sí", u"Oui", u"An", u"Sì"}},
    {"OFF", {u"Off", u"No", u"Non", u"Aus", u"No"}},
    {"FULLSCREEN", {u"Fullscreen", u"Pantalla completa", u"Plein écran", u"Vollbild", u"Schermo intero"}},
    {"BORDERLESS", {u"Borderless", u"Sin bordes", u"Sans bordure", u"Randlos", u"Senza bordi"}},
    {"WINDOWED", {u"Windowed", u"Ventana", u"Fenêtre", u"Fenster", u"Finestra"}},
    {"REFRESH RATE", {u"Monitor", u"Monitor", u"Écran", u"Monitor", u"Monitor"}},
    {"UNLIMITED", {u"Unlimited", u"Sin límite", u"Illimité", u"Unbegrenzt", u"Illimitato"}},
    {"NOT SUPPORTED", {u"Not supported", u"No disponible", u"Indisponible", u"Nicht verfügbar", u"Non disponibile"}},
    {"AUTOMATIC", {u"Automatic", u"Automático", u"Automatique", u"Automatisch", u"Automatico"}},
    {"STEREO", {u"Stereo", u"Estéreo", u"Stéréo", u"Stereo", u"Stereo"}},
    {"SURROUND", {u"Surround", u"Surround", u"Surround", u"Surround", u"Surround"}},
    {"MONO", {u"Mono", u"Mono", u"Mono", u"Mono", u"Mono"}},
};

Language CurrentLanguage() {
    uint32_t index = R32(kLanguage);
    return index < kLanguages ? Language(index) : English;
}

}  // namespace

namespace options_text {

std::u16string Translate(const std::string& panel_text) {
    for (const Word& w : kWords) {
        if (panel_text == w.panel) return w.text[CurrentLanguage()];
    }
    return std::u16string(panel_text.begin(), panel_text.end());
}

}  // namespace options_text
