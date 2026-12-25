#include "menu/menu_text.h"

#include <atomic>
#include <iterator>

#include "common/language.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kLanguage = 0x507E30;  // index into the string tables, in the order below
// the tables have Japanese too, which this executable never picks, and Portuguese is the port's own
enum Language { English, Spanish, French, German, Italian, kTables, Portuguese = kTables, kLanguages };

struct Word {
    const char* panel;
    const char16_t* text[kLanguages];
};

const Word kWords[] = {
    {"GENERAL", {u"General", u"General", u"Général", u"Allgemein", u"Generale", u"Geral"}},
    {"PC OPTIONS", {u"PC Options", u"Opciones de PC", u"Options PC", u"PC-Optionen", u"Opzioni PC", u"Opções de PC"}},
    {"VIDEO SETTINGS", {u"Video Settings", u"Ajustes vídeo", u"Réglages vidéo", u"Video", u"Video", u"Vídeo"}},
    {"GRAPHICS", {u"Graphics", u"Gráficos", u"Graphismes", u"Grafik", u"Grafica", u"Gráficos"}},
    {"CONTROLS", {u"Controls", u"Controles", u"Commandes", u"Steuerung", u"Comandi", u"Controles"}},
    {"CONTROLLER", {u"Controller", u"Mando", u"Manette", u"Controller", u"Controller", u"Controle"}},
    {"KEYBOARD AND MOUSE",
     {u"Keyboard & Mouse", u"Teclado y ratón", u"Clavier et souris", u"Tastatur & Maus", u"Tastiera e mouse",
      u"Teclado e mouse"}},
    {"SELECT", {u"Select", u"Seleccionar", u"Choisir", u"Auswählen", u"Seleziona", u"Escolher"}},
    {"GO BACK", {u"Back", u"Atrás", u"Retour", u"Zurück", u"Indietro", u"Voltar"}},
    {"RESET", {u"Reset", u"Restablecer", u"Rétablir", u"Zurücksetzen", u"Ripristina", u"Redefinir"}},
    {"PRESETS", {u"Presets", u"Predefinidos", u"Prédéfinis", u"Voreinstellungen", u"Predefiniti", u"Predefinições"}},
    {"PRESS A BUTTON",
     {u"Press a button", u"Pulsa un botón", u"Appuie sur un bouton", u"Knopf drücken", u"Premi un pulsante",
      u"Aperte um botão"}},
    {"MONITOR", {u"Monitor", u"Monitor", u"Écran", u"Monitor", u"Monitor", u"Monitor"}},
    {"DISPLAY MODE", {u"Mode", u"Modo", u"Mode", u"Modus", u"Modalità", u"Modo"}},
    {"RESOLUTION", {u"Resolution", u"Resolución", u"Résolution", u"Auflösung", u"Risoluzione", u"Resolução"}},
    {"RENDER RESOLUTION", {u"Render", u"Render", u"Rendu", u"Rendern", u"Rendering", u"Renderização"}},
    {"ULTRAWIDE", {u"Ultrawide", u"Ultrapanorámico", u"Ultra-large", u"Ultrawide", u"Ultrawide", u"Ultrawide"}},
    {"FILL WINDOW",
     {u"Fill Window", u"Llenar ventana", u"Remplir la fenêtre", u"Fenster füllen", u"Riempi finestra",
      u"Preencher janela"}},
    {"RACE DISPLAY", {u"Race Display", u"Indicadores", u"Affichage", u"Anzeige", u"Indicatori", u"HUD da corrida"}},
    {"SPEED UNIT", {u"Speed", u"Velocidad", u"Vitesse", u"Tempo", u"Velocità", u"Velocidade"}},
    {"KEEP SHAPE",
     {u"Keep Shape", u"Sin estirar", u"Sans étirer", u"Nicht strecken", u"Non deformare", u"Sem esticar"}},
    {"SHARP DISPLAY",
     {u"Sharp Display", u"Más nitidez", u"Plus net", u"Scharfe Anzeige", u"Più nitidezza", u"HUD nítida"}},
    {"DISPLAY SIZE", {u"Size", u"Tamaño", u"Taille", u"Größe", u"Dimensioni", u"Tamanho"}},
    {"DISPLAY MARGIN", {u"Margin", u"Margen", u"Marge", u"Rand", u"Margine", u"Margem"}},
    {"MAP ALIGNED",
     {u"Aligned Map", u"Mapa alineado", u"Carte alignée", u"Karte ausgerichtet", u"Mappa allineata", u"Mapa alinhado"}},
    {"GAUGES", {u"Gauges", u"Relojes", u"Compteurs", u"Instrumente", u"Strumenti", u"Mostradores"}},
    {"TIME AND POSITION",
     {u"Time & Position", u"Tiempo y puesto", u"Temps et place", u"Zeit & Platz", u"Tempo e posto",
      u"Tempo e posição"}},
    {"KEYBOARD TYPING",
     {u"Type on Keyboard", u"Escribir con teclado", u"Saisie au clavier", u"Tastatureingabe", u"Scrivi da tastiera",
      u"Digitar no teclado"}},
    {"NOTICE AT EDGE",
     {u"Notice at Edge", u"Aviso al borde", u"Avis au bord", u"Hinweis am Rand", u"Avviso al bordo",
      u"Aviso na borda"}},
    {"VERTICAL SYNC", {u"V-Sync", u"V-Sync", u"V-Sync", u"V-Sync", u"V-Sync", u"V-Sync"}},
    {"MAX FRAME RATE", {u"Max FPS", u"FPS máx.", u"FPS max.", u"Max. FPS", u"FPS max.", u"FPS máx."}},
    {"HDR OUTPUT", {u"HDR", u"HDR", u"HDR", u"HDR", u"HDR", u"HDR"}},
    {"COLOUR BLIND MODE",
     {u"Colour Blind", u"Daltonismo", u"Daltonisme", u"Farbenblind", u"Daltonismo", u"Daltonismo"}},
    {"RENDERER", {u"Renderer", u"Motor", u"Moteur", u"Renderer", u"Motore", u"Renderizador"}},
    {"MSAA", {u"MSAA", u"MSAA", u"MSAA", u"MSAA", u"MSAA", u"MSAA"}},
    {"UPSCALING", {u"Upscaling", u"Escalado", u"Mise à l'échelle", u"Hochskalierung", u"Upscaling", u"Upscaling"}},
    {"UPSCALING QUALITY",
     {u"Upscaling Quality", u"Calidad de escalado", u"Qualité d'échelle", u"Skalierung", u"Qualità upscaling",
      u"Qualidade do upscaling"}},
    {"FSR 1", {u"FSR 1", u"FSR 1", u"FSR 1", u"FSR 1", u"FSR 1", u"FSR 1"}},
    {"FSR 3", {u"FSR 3", u"FSR 3", u"FSR 3", u"FSR 3", u"FSR 3", u"FSR 3"}},
    {"DLSS", {u"DLSS", u"DLSS", u"DLSS", u"DLSS", u"DLSS", u"DLSS"}},
    {"NATIVE", {u"Native", u"Nativa", u"Native", u"Nativ", u"Nativa", u"Nativa"}},
    {"QUALITY", {u"Quality", u"Calidad", u"Qualité", u"Qualität", u"Qualità", u"Qualidade"}},
    {"BALANCED", {u"Balanced", u"Equilibrado", u"Équilibré", u"Ausgewogen", u"Bilanciato", u"Equilibrado"}},
    {"PERFORMANCE", {u"Performance", u"Rendimiento", u"Performance", u"Leistung", u"Prestazioni", u"Desempenho"}},
    {"ULTRA PERFORMANCE",
     {u"Ultra Performance", u"Ultra rendimiento", u"Ultra performance", u"Ultra-Leistung", u"Ultra prestazioni",
      u"Ultra desempenho"}},
    {"ANISOTROPIC FILTERING",
     {u"Anisotropic", u"Anisotrópico", u"Anisotrope", u"Anisotrop", u"Anisotropico", u"Anisotrópico"}},
    {"TEXTURE REPLACEMENT",
     {u"Custom Textures", u"Texturas", u"Textures", u"Eigene Texturen", u"Texture", u"Texturas próprias"}},
    {"DRAW DISTANCE",
     {u"Draw Distance", u"Distancia de visión", u"Distance d'affichage", u"Sichtweite", u"Distanza visiva",
      u"Distância de visão"}},
    {"LIGHTING", {u"Lighting", u"Luces y sombras", u"Éclairage", u"Beleuchtung", u"Luci e ombre", u"Luzes e sombras"}},
    {"EFFECTS", {u"Effects", u"Efectos", u"Effets", u"Effekte", u"Effetti", u"Efeitos"}},
    {"GLOW", {u"Glow", u"Resplandor", u"Halo lumineux", u"Leuchten", u"Bagliore", u"Brilho difuso"}},
    {"SPEED BLUR", {u"Speed Blur", u"Desenfoque", u"Flou de vitesse", u"Tempo-Unschärfe", u"Sfocatura", u"Desfoque"}},
    {"LIGHT TRAILS",
     {u"Light Trails", u"Estelas de luz", u"Traînées", u"Lichtspuren", u"Scie di luce", u"Rastros de luz"}},
    {"LIGHT GLOWS",
     {u"Light Glows", u"Brillo de luces", u"Éclat des feux", u"Lichtschein", u"Aloni di luce", u"Halo das luzes"}},
    {"SUN GLARE",
     {u"Sun Glare", u"Brillo del sol", u"Éclat du soleil", u"Sonnenlicht", u"Luce del sole", u"Brilho do sol"}},
    {"ROAD REFLECTIONS",
     {u"Road Reflections", u"Reflejos: calle", u"Reflets : route", u"Reflexe: Straße", u"Riflessi: strada",
      u"Reflexos: rua"}},
    {"CAR REFLECTIONS",
     {u"Car Reflections", u"Reflejos: coche", u"Reflets : voiture", u"Reflexe: Auto", u"Riflessi: auto",
      u"Reflexos: carro"}},
    {"HEADLIGHTS", {u"Headlights", u"Faros", u"Phares", u"Scheinwerfer", u"Fari", u"Faróis"}},
    {"HAZE", {u"Haze", u"Neblina", u"Brume", u"Dunst", u"Foschia", u"Névoa"}},
    {"SMOKE AND SPARKS",
     {u"Smoke & Sparks", u"Humo y chispas", u"Fumée, étincelles", u"Rauch & Funken", u"Fumo e scintille",
      u"Fumaça e faíscas"}},
    {"RAIN", {u"Rain", u"Lluvia", u"Pluie", u"Regen", u"Pioggia", u"Chuva"}},
    {"TRAFFIC SHADOWS",
     {u"Traffic Shadows", u"Sombras: tráfico", u"Ombres : trafic", u"Schatten: Verkehr", u"Ombre: traffico",
      u"Sombras: trânsito"}},
    {"AMBIENT OCCLUSION",
     {u"Ambient Occlusion", u"Oclusión ambiental", u"Occlusion ambiante", u"Umgebungsverdeckung",
      u"Occlusione ambientale", u"Oclusão de ambiente"}},
    {"DYNAMIC LIGHTS",
     {u"Dynamic Lights", u"Luces dinámicas", u"Lumières dynamiques", u"Dynamisches Licht", u"Luci dinamiche",
      u"Luzes dinâmicas"}},
    {"HEADLIGHT SHADOWS",
     {u"Headlight Shadows", u"Sombras de faros", u"Ombres : phares", u"Fahrlichtschatten", u"Ombre dei fari",
      u"Sombra: faróis"}},
    {"DISTANCE FOG",
     {u"Distance Fog", u"Niebla lejana", u"Brume lointaine", u"Fernnebel", u"Nebbia lontana", u"Neblina ao longe"}},
    {"LAMP SHADOWS",
     {u"Street Lamp Shadows", u"Sombras de farolas", u"Ombres : réverbères", u"Laternenschatten", u"Ombre dei lampioni",
      u"Sombra: postes"}},
    {"SHARP REFLECTIONS",
     {u"Sharp Reflections", u"Reflejos nítidos", u"Reflets nets", u"Scharfe Reflexe", u"Riflessi nitidi",
      u"Reflexos nítidos"}},
    {"SOFT CAR REFLECTIONS",
     {u"Soft Car Reflections", u"Reflejo suave: coche", u"Reflets doux : auto", u"Weiche Autoreflexe",
      u"Riflessi tenui: auto", u"Reflexo suave: carro"}},
    {"RAY TRACED SHADOWS",
     {u"Ray Traced Shadows", u"Ray tracing: sombras", u"Ray tracing : ombres", u"Raytracing: Schatten",
      u"Ray tracing: ombre", u"Ray tracing: sombras"}},
    {"RAY TRACED OCCLUSION",
     {u"Ray Traced Occlusion", u"Ray tracing: oclusión", u"Ray tracing : occlusion", u"Raytracing: Verdeckung",
      u"Ray tracing: occlusione", u"Ray tracing: oclusão"}},
    {"RAY TRACED ROAD",
     {u"Ray Traced Road", u"Ray tracing: calle", u"Ray tracing : route", u"Raytracing: Straße", u"Ray tracing: strada",
      u"Ray tracing: rua"}},
    {"RAY TRACED CARS",
     {u"Ray Traced Cars", u"Ray tracing: coches", u"Ray tracing : voitures", u"Raytracing: Autos", u"Ray tracing: auto",
      u"Ray tracing: carros"}},
    {"SOFT CAR SHADOW",
     {u"Soft Car Shadow", u"Sombra suave: coche", u"Ombre douce : voiture", u"Weicher Autoschatten",
      u"Ombra morbida: auto", u"Sombra suave: carro"}},
    {"PAUSE ON FOCUS LOSS",
     {u"Pause in Background", u"Pausa en segundo plano", u"Pause en arrière-plan", u"Pause im Hintergrund",
      u"Pausa in background", u"Pausar em segundo plano"}},
    {"AUDIO MODE", {u"Audio", u"Sonido", u"Audio", u"Audio", u"Audio", u"Áudio"}},
    {"ON", {u"On", u"Sí", u"Oui", u"An", u"Sì", u"Sim"}},
    {"OFF", {u"Off", u"No", u"Non", u"Aus", u"No", u"Não"}},
    {"FULLSCREEN",
     {u"Fullscreen", u"Pantalla completa", u"Plein écran", u"Vollbild", u"Schermo intero", u"Tela cheia"}},
    {"BORDERLESS", {u"Borderless", u"Sin bordes", u"Sans bordure", u"Randlos", u"Senza bordi", u"Sem bordas"}},
    {"WINDOWED", {u"Windowed", u"Ventana", u"Fenêtre", u"Fenster", u"Finestra", u"Janela"}},
    {"REFRESH RATE", {u"Monitor", u"Monitor", u"Écran", u"Monitor", u"Monitor", u"Monitor"}},
    {"UNLIMITED", {u"Unlimited", u"Sin límite", u"Illimité", u"Unbegrenzt", u"Illimitato", u"Sem limite"}},
    {"NOT SUPPORTED",
     {u"Not supported", u"No disponible", u"Indisponible", u"Nicht verfügbar", u"Non disponibile", u"Indisponível"}},
    {"AUTOMATIC", {u"Automatic", u"Automático", u"Automatique", u"Automatisch", u"Automatico", u"Automático"}},
    {"STEREO", {u"Stereo", u"Estéreo", u"Stéréo", u"Stereo", u"Stereo", u"Estéreo"}},
    {"SURROUND", {u"Surround", u"Surround", u"Surround", u"Surround", u"Surround", u"Surround"}},
    {"MONO", {u"Mono", u"Mono", u"Mono", u"Mono", u"Mono", u"Mono"}},
    {"LANGUAGE", {u"Language", u"Idioma", u"Langue", u"Sprache", u"Lingua", u"Idioma"}},
    {"CONSOLE TIMING",
     {u"Console Timing", u"Ritmo de consola", u"Rythme console", u"Konsolentempo", u"Ritmo console",
      u"Ritmo do console"}},
    {"LAUNCHER", {u"Launcher", u"Launcher", u"Launcher", u"Launcher", u"Launcher", u"Launcher"}},
    // each language in its own
    {"ENGLISH", {u"English", u"English", u"English", u"English", u"English", u"English"}},
    {"SPANISH", {u"Español", u"Español", u"Español", u"Español", u"Español", u"Español"}},
    {"FRENCH", {u"Français", u"Français", u"Français", u"Français", u"Français", u"Français"}},
    {"GERMAN", {u"Deutsch", u"Deutsch", u"Deutsch", u"Deutsch", u"Deutsch", u"Deutsch"}},
    {"ITALIAN", {u"Italiano", u"Italiano", u"Italiano", u"Italiano", u"Italiano", u"Italiano"}},
    {"PORTUGUESE",
     {u"Português (Brasil)", u"Português (Brasil)", u"Português (Brasil)", u"Português (Brasil)", u"Português (Brasil)",
      u"Português (Brasil)"}},
    {"KEY STEERING",
     {u"Key Steering", u"Giro con teclas", u"Direction clavier", u"Tastenlenkung", u"Sterzo da tastiera",
      u"Direção no teclado"}},
    {"GRADUAL", {u"Gradual", u"Gradual", u"Progressive", u"Allmählich", u"Graduale", u"Gradual"}},
    {"IMMEDIATE", {u"Immediate", u"Inmediato", u"Immédiate", u"Sofort", u"Immediato", u"Imediata"}},
    {"RESTART", {u"restart", u"reiniciar", u"redémarrer", u"Neustart", u"riavvio", u"reiniciar"}},
    {"PRESS A KEY",
     {u"Press a key", u"Pulsa una tecla", u"Appuie sur une touche", u"Taste drücken", u"Premi un tasto",
      u"Aperte uma tecla"}},
    // the controls, by their names in the settings file
    {"a", {u"A", u"A", u"A", u"A", u"A", u"A"}},
    {"b", {u"B", u"B", u"B", u"B", u"B", u"B"}},
    {"x", {u"X", u"X", u"X", u"X", u"X", u"X"}},
    {"y", {u"Y", u"Y", u"Y", u"Y", u"Y", u"Y"}},
    {"black", {u"Black", u"Negro", u"Noir", u"Schwarz", u"Nero", u"Preto"}},
    {"white", {u"White", u"Blanco", u"Blanc", u"Weiß", u"Bianco", u"Branco"}},
    {"start", {u"Start", u"Start", u"Start", u"Start", u"Start", u"Start"}},
    {"back", {u"Back", u"Back", u"Back", u"Back", u"Back", u"Back"}},
    {"right_trigger",
     {u"Right Trigger", u"Gatillo derecho", u"Gâchette droite", u"Rechter Trigger", u"Grilletto destro",
      u"Gatilho direito"}},
    {"left_trigger",
     {u"Left Trigger", u"Gatillo izquierdo", u"Gâchette gauche", u"Linker Trigger", u"Grilletto sinistro",
      u"Gatilho esquerdo"}},
    {"left_stick",
     {u"Left Stick", u"Stick izquierdo", u"Stick gauche", u"Linker Stick", u"Levetta sinistra", u"Analógico esquerdo"}},
    {"right_stick",
     {u"Right Stick", u"Stick derecho", u"Stick droit", u"Rechter Stick", u"Levetta destra", u"Analógico direito"}},
    {"left_stick_up",
     {u"Left Stick Up", u"Stick izq. arriba", u"Stick G. haut", u"L. Stick oben", u"Levetta sin. su",
      u"Analógico esq. cima"}},
    {"left_stick_down",
     {u"Left Stick Down", u"Stick izq. abajo", u"Stick G. bas", u"L. Stick unten", u"Levetta sin. giù",
      u"Analógico esq. baixo"}},
    {"left_stick_left",
     {u"Left Stick Left", u"Stick izq. izquierda", u"Stick G. gauche", u"L. Stick links", u"Levetta sin. sinistra",
      u"Analógico esq. esquerda"}},
    {"left_stick_right",
     {u"Left Stick Right", u"Stick izq. derecha", u"Stick G. droite", u"L. Stick rechts", u"Levetta sin. destra",
      u"Analógico esq. direita"}},
    {"right_stick_up",
     {u"Right Stick Up", u"Stick der. arriba", u"Stick D. haut", u"R. Stick oben", u"Levetta des. su",
      u"Analógico dir. cima"}},
    {"right_stick_down",
     {u"Right Stick Down", u"Stick der. abajo", u"Stick D. bas", u"R. Stick unten", u"Levetta des. giù",
      u"Analógico dir. baixo"}},
    {"right_stick_left",
     {u"Right Stick Left", u"Stick der. izquierda", u"Stick D. gauche", u"R. Stick links", u"Levetta des. sinistra",
      u"Analógico dir. esquerda"}},
    {"right_stick_right",
     {u"Right Stick Right", u"Stick der. derecha", u"Stick D. droite", u"R. Stick rechts", u"Levetta des. destra",
      u"Analógico dir. direita"}},
    {"left_thumb",
     {u"Left Stick Press", u"Pulsar stick izq.", u"Appui stick G.", u"L. Stick drücken", u"Premi levetta sin.",
      u"Clique analógico esq."}},
    {"right_thumb",
     {u"Right Stick Press", u"Pulsar stick der.", u"Appui stick D.", u"R. Stick drücken", u"Premi levetta des.",
      u"Clique analógico dir."}},
    {"dpad_up",
     {u"D-pad Up", u"Cruceta arriba", u"Croix haut", u"Steuerkreuz oben", u"Tasto dir. su", u"Direcional cima"}},
    {"dpad_down",
     {u"D-pad Down", u"Cruceta abajo", u"Croix bas", u"Steuerkreuz unten", u"Tasto dir. giù", u"Direcional baixo"}},
    {"dpad_left",
     {u"D-pad Left", u"Cruceta izquierda", u"Croix gauche", u"Steuerkreuz links", u"Tasto dir. sinistra",
      u"Direcional esquerda"}},
    {"dpad_right",
     {u"D-pad Right", u"Cruceta derecha", u"Croix droite", u"Steuerkreuz rechts", u"Tasto dir. destra",
      u"Direcional direita"}},
    // the keys, by theirs in capitals
    {"UP", {u"Up", u"Arriba", u"Haut", u"Oben", u"Su", u"Cima"}},
    {"DOWN", {u"Down", u"Abajo", u"Bas", u"Unten", u"Giù", u"Baixo"}},
    {"LEFT", {u"Left", u"Izquierda", u"Gauche", u"Links", u"Sinistra", u"Esquerda"}},
    {"RIGHT", {u"Right", u"Derecha", u"Droite", u"Rechts", u"Destra", u"Direita"}},
    {"ENTER", {u"Enter", u"Intro", u"Entrée", u"Enter", u"Invio", u"Enter"}},
    {"ESCAPE", {u"Esc", u"Esc", u"Échap", u"Esc", u"Esc", u"Esc"}},
    {"SPACE", {u"Space", u"Espacio", u"Espace", u"Leertaste", u"Spazio", u"Espaço"}},
    {"TAB", {u"Tab", u"Tab", u"Tab", u"Tab", u"Tab", u"Tab"}},
    {"BACKSPACE", {u"Backspace", u"Retroceso", u"Retour arr.", u"Rücktaste", u"Backspace", u"Backspace"}},
    {"CAPSLOCK", {u"Caps Lock", u"Bloq Mayús", u"Verr. maj.", u"Feststelltaste", u"Bloc Maiusc", u"Caps Lock"}},
    {"SHIFT", {u"Shift", u"Mayús", u"Maj", u"Umschalt", u"Maiusc", u"Shift"}},
    {"LSHIFT", {u"Left Shift", u"Mayús izq.", u"Maj gauche", u"Umschalt links", u"Maiusc sin.", u"Shift esq."}},
    {"RSHIFT", {u"Right Shift", u"Mayús der.", u"Maj droite", u"Umschalt rechts", u"Maiusc des.", u"Shift dir."}},
    {"CTRL", {u"Ctrl", u"Ctrl", u"Ctrl", u"Strg", u"Ctrl", u"Ctrl"}},
    {"LCTRL", {u"Left Ctrl", u"Ctrl izq.", u"Ctrl gauche", u"Strg links", u"Ctrl sin.", u"Ctrl esq."}},
    {"RCTRL", {u"Right Ctrl", u"Ctrl der.", u"Ctrl droite", u"Strg rechts", u"Ctrl des.", u"Ctrl dir."}},
    {"ALT", {u"Alt", u"Alt", u"Alt", u"Alt", u"Alt", u"Alt"}},
    {"INSERT", {u"Insert", u"Insert", u"Inser", u"Einfg", u"Ins", u"Insert"}},
    {"DELETE", {u"Delete", u"Supr", u"Suppr", u"Entf", u"Canc", u"Delete"}},
    {"HOME", {u"Home", u"Inicio", u"Origine", u"Pos1", u"Home", u"Home"}},
    {"END", {u"End", u"Fin", u"Fin", u"Ende", u"Fine", u"End"}},
    {"PAGEUP", {u"Page Up", u"Re Pág", u"Page préc.", u"Bild auf", u"Pag su", u"Page Up"}},
    {"PAGEDOWN", {u"Page Down", u"Av Pág", u"Page suiv.", u"Bild ab", u"Pag giù", u"Page Down"}},
    {"MULTIPLY", {u"Num *", u"Num *", u"Num *", u"Num *", u"Num *", u"Num *"}},
    {"ADD", {u"Num +", u"Num +", u"Num +", u"Num +", u"Num +", u"Num +"}},
    {"SUBTRACT", {u"Num -", u"Num -", u"Num -", u"Num -", u"Num -", u"Num -"}},
    {"DECIMAL", {u"Num .", u"Num .", u"Num .", u"Num ,", u"Num .", u"Num ,"}},
    {"DIVIDE", {u"Num /", u"Num /", u"Num /", u"Num /", u"Num /", u"Num /"}},
    {"GRAVE ACCENT", {u"Grave", u"Acento grave", u"Accent grave", u"Gravis", u"Accento grave", u"Crase"}},
    {"ACUTE ACCENT", {u"Acute", u"Acento agudo", u"Accent aigu", u"Akut", u"Accento acuto", u"Acento agudo"}},
    {"MOUSE_LEFT",
     {u"Left Click", u"Clic izquierdo", u"Clic gauche", u"Linksklick", u"Clic sinistro", u"Clique esquerdo"}},
    {"MOUSE_RIGHT",
     {u"Right Click", u"Clic derecho", u"Clic droit", u"Rechtsklick", u"Clic destro", u"Clique direito"}},
    {"MOUSE_MIDDLE",
     {u"Middle Click", u"Clic central", u"Clic central", u"Mittelklick", u"Clic centrale", u"Clique do meio"}},
    {"MOUSE_4", {u"Mouse 4", u"Ratón 4", u"Souris 4", u"Maus 4", u"Mouse 4", u"Mouse 4"}},
    {"MOUSE_5", {u"Mouse 5", u"Ratón 5", u"Souris 5", u"Maus 5", u"Mouse 5", u"Mouse 5"}},
};

std::atomic<uint32_t> g_asked = 0;

Language FromId(uint32_t id) {
    switch (id) {
        case language::Spanish:
            return Spanish;
        case language::French:
            return French;
        case language::German:
            return German;
        case language::Italian:
            return Italian;
        case language::Portuguese:
            return Portuguese;
        default:
            return English;
    }
}

Language CurrentLanguage() {
    if (uint32_t asked = g_asked) return FromId(asked);
    if (language::Translated()) return Portuguese;
    uint32_t index = R32(kLanguage);
    return index < kTables ? Language(index) : English;
}

}  // namespace

namespace menu_text {

void Use(uint32_t language) { g_asked = language; }

std::u16string Translate(const std::string& panel_text) {
    for (const Word& w : kWords) {
        if (panel_text == w.panel) return w.text[CurrentLanguage()];
    }
    return std::u16string(panel_text.begin(), panel_text.end());
}

}  // namespace menu_text
