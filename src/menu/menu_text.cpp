#include "menu/menu_text.h"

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
    {"GENERAL", {u"General", u"General", u"Général", u"Allgemein", u"Generale"}},
    {"PC OPTIONS", {u"PC Options", u"Opciones de PC", u"Options PC", u"PC-Optionen", u"Opzioni PC"}},
    {"VIDEO SETTINGS", {u"Video Settings", u"Ajustes vídeo", u"Réglages vidéo", u"Video", u"Video"}},
    {"GRAPHICS", {u"Graphics", u"Gráficos", u"Graphismes", u"Grafik", u"Grafica"}},
    {"CONTROLS", {u"Controls", u"Controles", u"Commandes", u"Steuerung", u"Comandi"}},
    {"CONTROLLER", {u"Controller", u"Mando", u"Manette", u"Controller", u"Controller"}},
    {"KEYBOARD AND MOUSE",
     {u"Keyboard & Mouse", u"Teclado y ratón", u"Clavier et souris", u"Tastatur & Maus", u"Tastiera e mouse"}},
    {"SELECT", {u"Select", u"Seleccionar", u"Choisir", u"Auswählen", u"Seleziona"}},
    {"GO BACK", {u"Back", u"Atrás", u"Retour", u"Zurück", u"Indietro"}},
    {"RESET", {u"Reset", u"Restablecer", u"Rétablir", u"Zurücksetzen", u"Ripristina"}},
    {"PRESETS", {u"Presets", u"Predefinidos", u"Prédéfinis", u"Voreinstellungen", u"Predefiniti"}},
    {"PRESS A BUTTON",
     {u"Press a button", u"Pulsa un botón", u"Appuie sur un bouton", u"Knopf drücken", u"Premi un pulsante"}},
    {"MONITOR", {u"Monitor", u"Monitor", u"Écran", u"Monitor", u"Monitor"}},
    {"DISPLAY MODE", {u"Mode", u"Modo", u"Mode", u"Modus", u"Modalità"}},
    {"RESOLUTION", {u"Resolution", u"Resolución", u"Résolution", u"Auflösung", u"Risoluzione"}},
    {"RENDER RESOLUTION", {u"Render", u"Render", u"Rendu", u"Rendern", u"Rendering"}},
    {"ULTRAWIDE", {u"Ultrawide", u"Ultrapanorámico", u"Ultra-large", u"Ultrawide", u"Ultrawide"}},
    {"NOTICE AT EDGE", {u"Notice at Edge", u"Aviso al borde", u"Avis au bord", u"Hinweis am Rand", u"Avviso al bordo"}},
    {"VERTICAL SYNC", {u"V-Sync", u"V-Sync", u"V-Sync", u"V-Sync", u"V-Sync"}},
    {"MAX FRAME RATE", {u"Max FPS", u"FPS máx.", u"FPS max.", u"Max. FPS", u"FPS max."}},
    {"HDR OUTPUT", {u"HDR", u"HDR", u"HDR", u"HDR", u"HDR"}},
    {"COLOUR BLIND MODE", {u"Colour Blind", u"Daltonismo", u"Daltonisme", u"Farbenblind", u"Daltonismo"}},
    {"RENDERER", {u"Renderer", u"Motor", u"Moteur", u"Renderer", u"Motore"}},
    {"MSAA", {u"MSAA", u"MSAA", u"MSAA", u"MSAA", u"MSAA"}},
    {"ANISOTROPIC FILTERING", {u"Anisotropic", u"Anisotrópico", u"Anisotrope", u"Anisotrop", u"Anisotropico"}},
    {"TEXTURE REPLACEMENT", {u"Custom Textures", u"Texturas", u"Textures", u"Eigene Texturen", u"Texture"}},
    {"DRAW DISTANCE",
     {u"Draw Distance", u"Distancia de visión", u"Distance d'affichage", u"Sichtweite", u"Distanza visiva"}},
    {"EFFECTS", {u"Effects", u"Efectos", u"Effets", u"Effekte", u"Effetti"}},
    {"GLOW", {u"Glow", u"Resplandor", u"Halo lumineux", u"Leuchten", u"Bagliore"}},
    {"SPEED BLUR", {u"Speed Blur", u"Desenfoque", u"Flou de vitesse", u"Tempo-Unschärfe", u"Sfocatura"}},
    {"LIGHT TRAILS", {u"Light Trails", u"Estelas de luz", u"Traînées", u"Lichtspuren", u"Scie di luce"}},
    {"LIGHT GLOWS", {u"Light Glows", u"Brillo de luces", u"Éclat des feux", u"Lichtschein", u"Aloni di luce"}},
    {"SUN GLARE", {u"Sun Glare", u"Brillo del sol", u"Éclat du soleil", u"Sonnenlicht", u"Luce del sole"}},
    {"ROAD REFLECTIONS",
     {u"Road Reflections", u"Reflejos: calle", u"Reflets : route", u"Reflexe: Straße", u"Riflessi: strada"}},
    {"CAR REFLECTIONS",
     {u"Car Reflections", u"Reflejos: coche", u"Reflets : voiture", u"Reflexe: Auto", u"Riflessi: auto"}},
    {"HEADLIGHTS", {u"Headlights", u"Faros", u"Phares", u"Scheinwerfer", u"Fari"}},
    {"HAZE", {u"Haze", u"Neblina", u"Brume", u"Dunst", u"Foschia"}},
    {"SMOKE AND SPARKS",
     {u"Smoke & Sparks", u"Humo y chispas", u"Fumée, étincelles", u"Rauch & Funken", u"Fumo e scintille"}},
    {"RAIN", {u"Rain", u"Lluvia", u"Pluie", u"Regen", u"Pioggia"}},
    {"TRAFFIC SHADOWS",
     {u"Traffic Shadows", u"Sombras: tráfico", u"Ombres : trafic", u"Schatten: Verkehr", u"Ombre: traffico"}},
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
    {"LANGUAGE", {u"Language", u"Idioma", u"Langue", u"Sprache", u"Lingua"}},
    {"KEY STEERING",
     {u"Key Steering", u"Giro con teclas", u"Direction clavier", u"Tastenlenkung", u"Sterzo da tastiera"}},
    {"GRADUAL", {u"Gradual", u"Gradual", u"Progressive", u"Allmählich", u"Graduale"}},
    {"IMMEDIATE", {u"Immediate", u"Inmediato", u"Immédiate", u"Sofort", u"Immediato"}},
    {"RESTART", {u"restart", u"reiniciar", u"redémarrer", u"Neustart", u"riavvio"}},
    {"PRESS A KEY",
     {u"Press a key", u"Pulsa una tecla", u"Appuie sur une touche", u"Taste drücken", u"Premi un tasto"}},
    // the controls, by their names in the settings file
    {"a", {u"A", u"A", u"A", u"A", u"A"}},
    {"b", {u"B", u"B", u"B", u"B", u"B"}},
    {"x", {u"X", u"X", u"X", u"X", u"X"}},
    {"y", {u"Y", u"Y", u"Y", u"Y", u"Y"}},
    {"black", {u"Black", u"Negro", u"Noir", u"Schwarz", u"Nero"}},
    {"white", {u"White", u"Blanco", u"Blanc", u"Weiß", u"Bianco"}},
    {"start", {u"Start", u"Start", u"Start", u"Start", u"Start"}},
    {"back", {u"Back", u"Back", u"Back", u"Back", u"Back"}},
    {"right_trigger",
     {u"Right Trigger", u"Gatillo derecho", u"Gâchette droite", u"Rechter Trigger", u"Grilletto destro"}},
    {"left_trigger",
     {u"Left Trigger", u"Gatillo izquierdo", u"Gâchette gauche", u"Linker Trigger", u"Grilletto sinistro"}},
    {"left_stick", {u"Left Stick", u"Stick izquierdo", u"Stick gauche", u"Linker Stick", u"Levetta sinistra"}},
    {"right_stick", {u"Right Stick", u"Stick derecho", u"Stick droit", u"Rechter Stick", u"Levetta destra"}},
    {"left_stick_up", {u"Left Stick Up", u"Stick izq. arriba", u"Stick G. haut", u"L. Stick oben", u"Levetta sin. su"}},
    {"left_stick_down",
     {u"Left Stick Down", u"Stick izq. abajo", u"Stick G. bas", u"L. Stick unten", u"Levetta sin. giù"}},
    {"left_stick_left",
     {u"Left Stick Left", u"Stick izq. izquierda", u"Stick G. gauche", u"L. Stick links", u"Levetta sin. sinistra"}},
    {"left_stick_right",
     {u"Left Stick Right", u"Stick izq. derecha", u"Stick G. droite", u"L. Stick rechts", u"Levetta sin. destra"}},
    {"right_stick_up",
     {u"Right Stick Up", u"Stick der. arriba", u"Stick D. haut", u"R. Stick oben", u"Levetta des. su"}},
    {"right_stick_down",
     {u"Right Stick Down", u"Stick der. abajo", u"Stick D. bas", u"R. Stick unten", u"Levetta des. giù"}},
    {"right_stick_left",
     {u"Right Stick Left", u"Stick der. izquierda", u"Stick D. gauche", u"R. Stick links", u"Levetta des. sinistra"}},
    {"right_stick_right",
     {u"Right Stick Right", u"Stick der. derecha", u"Stick D. droite", u"R. Stick rechts", u"Levetta des. destra"}},
    {"left_thumb",
     {u"Left Stick Press", u"Pulsar stick izq.", u"Appui stick G.", u"L. Stick drücken", u"Premi levetta sin."}},
    {"right_thumb",
     {u"Right Stick Press", u"Pulsar stick der.", u"Appui stick D.", u"R. Stick drücken", u"Premi levetta des."}},
    {"dpad_up", {u"D-pad Up", u"Cruceta arriba", u"Croix haut", u"Steuerkreuz oben", u"Tasto dir. su"}},
    {"dpad_down", {u"D-pad Down", u"Cruceta abajo", u"Croix bas", u"Steuerkreuz unten", u"Tasto dir. giù"}},
    {"dpad_left", {u"D-pad Left", u"Cruceta izquierda", u"Croix gauche", u"Steuerkreuz links", u"Tasto dir. sinistra"}},
    {"dpad_right", {u"D-pad Right", u"Cruceta derecha", u"Croix droite", u"Steuerkreuz rechts", u"Tasto dir. destra"}},
    // the keys, by theirs in capitals
    {"UP", {u"Up", u"Arriba", u"Haut", u"Oben", u"Su"}},
    {"DOWN", {u"Down", u"Abajo", u"Bas", u"Unten", u"Giù"}},
    {"LEFT", {u"Left", u"Izquierda", u"Gauche", u"Links", u"Sinistra"}},
    {"RIGHT", {u"Right", u"Derecha", u"Droite", u"Rechts", u"Destra"}},
    {"ENTER", {u"Enter", u"Intro", u"Entrée", u"Enter", u"Invio"}},
    {"ESCAPE", {u"Esc", u"Esc", u"Échap", u"Esc", u"Esc"}},
    {"SPACE", {u"Space", u"Espacio", u"Espace", u"Leertaste", u"Spazio"}},
    {"TAB", {u"Tab", u"Tab", u"Tab", u"Tab", u"Tab"}},
    {"BACKSPACE", {u"Backspace", u"Retroceso", u"Retour arr.", u"Rücktaste", u"Backspace"}},
    {"CAPSLOCK", {u"Caps Lock", u"Bloq Mayús", u"Verr. maj.", u"Feststelltaste", u"Bloc Maiusc"}},
    {"SHIFT", {u"Shift", u"Mayús", u"Maj", u"Umschalt", u"Maiusc"}},
    {"LSHIFT", {u"Left Shift", u"Mayús izq.", u"Maj gauche", u"Umschalt links", u"Maiusc sin."}},
    {"RSHIFT", {u"Right Shift", u"Mayús der.", u"Maj droite", u"Umschalt rechts", u"Maiusc des."}},
    {"CTRL", {u"Ctrl", u"Ctrl", u"Ctrl", u"Strg", u"Ctrl"}},
    {"LCTRL", {u"Left Ctrl", u"Ctrl izq.", u"Ctrl gauche", u"Strg links", u"Ctrl sin."}},
    {"RCTRL", {u"Right Ctrl", u"Ctrl der.", u"Ctrl droite", u"Strg rechts", u"Ctrl des."}},
    {"ALT", {u"Alt", u"Alt", u"Alt", u"Alt", u"Alt"}},
    {"INSERT", {u"Insert", u"Insert", u"Inser", u"Einfg", u"Ins"}},
    {"DELETE", {u"Delete", u"Supr", u"Suppr", u"Entf", u"Canc"}},
    {"HOME", {u"Home", u"Inicio", u"Origine", u"Pos1", u"Home"}},
    {"END", {u"End", u"Fin", u"Fin", u"Ende", u"Fine"}},
    {"PAGEUP", {u"Page Up", u"Re Pág", u"Page préc.", u"Bild auf", u"Pag su"}},
    {"PAGEDOWN", {u"Page Down", u"Av Pág", u"Page suiv.", u"Bild ab", u"Pag giù"}},
    {"MULTIPLY", {u"Num *", u"Num *", u"Num *", u"Num *", u"Num *"}},
    {"ADD", {u"Num +", u"Num +", u"Num +", u"Num +", u"Num +"}},
    {"SUBTRACT", {u"Num -", u"Num -", u"Num -", u"Num -", u"Num -"}},
    {"DECIMAL", {u"Num .", u"Num .", u"Num .", u"Num ,", u"Num ."}},
    {"DIVIDE", {u"Num /", u"Num /", u"Num /", u"Num /", u"Num /"}},
    {"GRAVE ACCENT", {u"Grave", u"Acento grave", u"Accent grave", u"Gravis", u"Accento grave"}},
    {"ACUTE ACCENT", {u"Acute", u"Acento agudo", u"Accent aigu", u"Akut", u"Accento acuto"}},
    {"MOUSE_LEFT", {u"Left Click", u"Clic izquierdo", u"Clic gauche", u"Linksklick", u"Clic sinistro"}},
    {"MOUSE_RIGHT", {u"Right Click", u"Clic derecho", u"Clic droit", u"Rechtsklick", u"Clic destro"}},
    {"MOUSE_MIDDLE", {u"Middle Click", u"Clic central", u"Clic central", u"Mittelklick", u"Clic centrale"}},
    {"MOUSE_4", {u"Mouse 4", u"Ratón 4", u"Souris 4", u"Maus 4", u"Mouse 4"}},
    {"MOUSE_5", {u"Mouse 5", u"Ratón 5", u"Souris 5", u"Maus 5", u"Mouse 5"}},
};

Language CurrentLanguage() {
    uint32_t index = R32(kLanguage);
    return index < kLanguages ? Language(index) : English;
}

}  // namespace

namespace menu_text {

std::u16string Translate(const std::string& panel_text) {
    for (const Word& w : kWords) {
        if (panel_text == w.panel) return w.text[CurrentLanguage()];
    }
    return std::u16string(panel_text.begin(), panel_text.end());
}

}  // namespace menu_text
