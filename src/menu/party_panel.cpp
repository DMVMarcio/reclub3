#include "menu/party_panel.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "app/app.h"
#include "common/language.h"
#include "common/party.h"
#include "common/free_camera.h"
#include "common/sandbox.h"
#include "core/input.h"
#include "menu/fonts.h"
#include "menu/panel_settings.h"

namespace party_panel {
namespace {

// Exact MC3 Launcher palette (src/launcher/ui.h).
constexpr ImU32 kAmber = IM_COL32(250, 163, 33, 255);
constexpr ImU32 kAmberSoft = IM_COL32(250, 163, 33, 46);
constexpr ImU32 kRed = IM_COL32(209, 28, 23, 255);
constexpr ImU32 kRedDark = IM_COL32(150, 14, 12, 235);
constexpr ImU32 kGreen = IM_COL32(107, 219, 120, 255);
constexpr ImU32 kText = IM_COL32(242, 242, 240, 255);
constexpr ImU32 kDarkText = IM_COL32(14, 14, 16, 255);
constexpr ImU32 kDim = IM_COL32(242, 242, 240, 160);
constexpr ImU32 kBg = IM_COL32(8, 8, 10, 236);
constexpr ImU32 kCard = IM_COL32(20, 20, 24, 224);
constexpr ImU32 kCardHover = IM_COL32(34, 31, 30, 238);
constexpr ImU32 kLine = IM_COL32(255, 255, 255, 24);
constexpr ImU32 kLineLit = IM_COL32(250, 163, 33, 180);

ImFont* g_body = nullptr;
ImFont* g_strong = nullptr;
ImFont* g_heading = nullptr;

std::array<char, 16> g_host_address{};
int g_selected_city = 0;
int g_selected_kind = 0;  // 0 = Career Race, 1 = Arcade Race, 2 = Arcade Cruise, 3 = Change City
int g_selected_event = 0;
constexpr int kSandboxTab = panel_settings::kTabCount;
constexpr int kTotalTabs = panel_settings::kTabCount + 1;

bool g_open = false;
int g_tab = 0;  // 0 = Party, 1..7 = Settings pages (panel_settings), 8 = Sandbox / Dev
int g_focus_row = 0;
int g_settings_rows = 0;

bool g_prev_combo = false;
bool g_prev_up = false, g_prev_down = false, g_prev_left = false, g_prev_right = false;
bool g_prev_a = false, g_prev_b = false, g_prev_lt = false, g_prev_rt = false;

constexpr const char* kCities[] = {"San Diego", "Atlanta", "Detroit", "Tokyo"};
constexpr const char* kKindsEn[] = {"Career Race", "Arcade Race", "Arcade Cruise", "Change City"};
constexpr const char* kKindsPt[] = {"Corrida de Carreira", "Corrida Arcade", "Passeio Arcade", "Trocar Cidade"};
constexpr const char* kEvents[][3] = {
    {"Rites of Passage", "Balboa Park", "Gaslamp Quarter"},
    {"Downtown Loop", "Midtown Dash", "Buckhead Run"},
    {"Woodward Sprint", "Industrial Run", "Riverfront Circuit"},
    {"Shibuya Drift", "Shinjuku Express", "Wangan Highway"},
};

bool IsPt() { return language::Translated(); }
const char* Tr(const char* en, const char* pt) { return IsPt() ? pt : en; }
const char* const* Kinds() { return IsPt() ? kKindsPt : kKindsEn; }
const char* CityName(uint8_t city) { return city < 4 ? kCities[city] : "-"; }
float Unit(float h) { return std::max(h / 900.0f, 0.78f); }

ImFont* BodyFont() { return g_body ? g_body : ImGui::GetFont(); }
ImFont* StrongFont() { return g_strong ? g_strong : ImGui::GetFont(); }
ImFont* HeadingFont() { return g_heading ? g_heading : ImGui::GetFont(); }

const char* Name(party::Presence presence) {
    using enum party::Presence;
    switch (presence) {
        case Menu:
            return Tr("Menu", "Menu");
        case Loading:
            return Tr("Loading", "Carregando");
        case Driving:
            return Tr("Driving", "Dirigindo");
        case Paused:
            return Tr("Paused", "Pausado");
        case Garage:
            return Tr("Garage", "Garagem");
        default:
            return "";
    }
}

const char* Name(party::State state) {
    using enum party::State;
    switch (state) {
        case Starting:
            return Tr("CONNECTING...", "CONECTANDO...");
        case Hosting:
            return Tr("HOSTING PARTY", "HOSPEDANDO PARTY");
        case Joined:
            return Tr("CONNECTED", "CONECTADO");
        case InvalidAddress:
            return Tr("Invalid IPv4 address", "Endereco IPv4 invalido");
        case ListenFailed:
            return Tr("Could not open party port", "Erro ao abrir porta da party");
        case ConnectionFailed:
            return Tr("Could not join party", "Nao foi possivel entrar na party");
        case Disconnected:
            return Tr("Party disconnected", "Conexao com a party encerrada");
        default:
            return Tr("OFFLINE", "OFFLINE");
    }
}

const char* Name(party::ActivityKind kind) {
    using enum party::ActivityKind;
    switch (kind) {
        case Cruise:
            return Tr("Career City", "Cidade Carreira");
        case CareerRace:
            return Tr("Career Race", "Corrida de Carreira");
        case ArcadeRace:
            return Tr("Arcade Race", "Corrida Arcade");
        case ArcadeCruise:
            return Tr("Arcade Cruise", "Passeio Arcade");
        case ChangeCity:
            return Tr("Change City", "Trocar Cidade");
        default:
            return "-";
    }
}

const char* Name(party::Vote vote) {
    using enum party::Vote;
    switch (vote) {
        case Accepted:
            return Tr("Accepted", "Aceitou");
        case Declined:
            return Tr("Declined", "Recusou");
        default:
            return Tr("Pending", "Aguardando");
    }
}

struct PartyCareerOption {
    uint8_t city = 0;
    uint16_t event_id = 0;
    int16_t race_idx = -1;
    bool is_tournament = false;
    bool is_hookman = false;
    uint32_t cash = 0;
    uint8_t owner_slot = party::kNoSlot;  // non-local player who owns this event (when helper is assisting them)
    std::string name;
};

bool HasActiveEvent(const party::CareerProgress& cp, uint16_t event_id) {
    const uint16_t n = std::min<uint16_t>(cp.active_count, uint16_t(party::kMaxSyncEvents));
    for (uint16_t i = 0; i < n; ++i) {
        if (cp.active_events[i] == event_id) return true;
    }
    return false;
}

bool IsPartyEligibleEvent(const party::Room& room, uint8_t city, uint16_t event_id) {
    bool any_owner = false;
    uint16_t min_owner_done = 0xFFFFu;
    for (unsigned i = 0; i < party::kCapacity; ++i) {
        if (room.members[i].presence == party::Presence::Empty) continue;
        const auto& cp = room.career[i];
        if (!cp.valid) return false;
        if ((cp.unlocked_cities_mask & uint8_t(1u << city)) == 0) return false;
        if (HasActiveEvent(cp, event_id)) {
            any_owner = true;
            if (cp.completed_count < min_owner_done) min_owner_done = cp.completed_count;
        }
    }
    if (!any_owner) return false;
    for (unsigned i = 0; i < party::kCapacity; ++i) {
        if (room.members[i].presence == party::Presence::Empty) continue;
        const auto& cp = room.career[i];
        if (HasActiveEvent(cp, event_id)) continue;
        if (cp.completed_count <= min_owner_done) return false;
    }
    return true;
}

// Build the shared list of party-eligible Career events for `city`, merging ALL connected members' unlocked
// events (prioritizing the least-progressed player's events!) so an advanced Host can directly start a friend's
// unlocked races/Hookmen to help them progress.
std::vector<PartyCareerOption> CityCareerEvents(const party::Room& room, uint8_t city) {
    std::vector<PartyCareerOption> out;
    auto push_unique = [&](const PartyCareerOption& opt) {
        if (!opt.event_id || opt.city != city) return;
        for (const auto& existing : out) {
            if (existing.event_id == opt.event_id) return;
        }
        out.push_back(opt);
    };

    const bool active = room.state == party::State::Hosting || room.state == party::State::Joined;
    if (active) {
        const auto& local_cp = room.career[room.local];
        // Visit the guide slot (least-progressed player) first so their progression events are front and center.
        std::array<unsigned, party::kCapacity> order{};
        unsigned ord_n = 0;
        if (room.career_guide_slot < party::kCapacity) order[ord_n++] = room.career_guide_slot;
        for (unsigned i = 0; i < party::kCapacity; ++i) {
            if (i != room.career_guide_slot) order[ord_n++] = i;
        }

        for (unsigned oi = 0; oi < ord_n; ++oi) {
            const unsigned slot = order[oi];
            if (room.members[slot].presence == party::Presence::Empty) continue;
            const auto& cp = room.career[slot];
            if (!cp.valid) continue;
            const uint16_t dn = std::min<uint16_t>(cp.detail_count, uint16_t(party::kMaxSyncEventDetails));
            for (uint16_t k = 0; k < dn; ++k) {
                const auto& d = cp.event_details[k];
                if (d.city != city || d.event_id == 0) continue;
                if (!IsPartyEligibleEvent(room, city, d.event_id)) continue;
                const bool in_local = local_cp.valid && HasActiveEvent(local_cp, d.event_id);
                push_unique({
                    .city = d.city,
                    .event_id = d.event_id,
                    .race_idx = d.race_idx,
                    .is_tournament = (d.flags & 1u) != 0,
                    .is_hookman = (d.flags & 2u) != 0,
                    .cash = d.cash,
                    .owner_slot = in_local ? party::kNoSlot : uint8_t(slot),
                    .name = d.name.data(),
                });
            }
        }
        return out;
    }

    std::array<party::CareerEventSummary, party::kMaxSyncEvents> all{};
    const size_t n = party::GetLocalCareerEvents(all);
    for (size_t i = 0; i < n; ++i) {
        if (all[i].city != city) continue;
        push_unique({
            .city = all[i].city,
            .event_id = all[i].event_id,
            .race_idx = all[i].race_idx,
            .is_tournament = all[i].is_tournament,
            .is_hookman = all[i].is_hookman,
            .cash = all[i].cash,
            .owner_slot = party::kNoSlot,
            .name = all[i].name.data(),
        });
    }
    return out;
}

std::string FormatCareerEventLabel(const PartyCareerOption& e) {
    std::string out;
    if (e.owner_slot < party::kCapacity) {
        char ptag[16];
        std::snprintf(ptag, sizeof(ptag), "[P%u] ", unsigned(e.owner_slot + 1));
        out += ptag;
    }
    if (e.is_tournament)
        out += Tr("[Tournament] ", "[Torneio] ");
    else if (e.is_hookman)
        out += Tr("[Rival] ", "[Rival] ");
    out += e.name;
    if (e.cash > 0) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), " ($%u)", e.cash);
        out += buf;
    }
    return out;
}

void ProposeCurrent() {
    const party::Room room = party::Snapshot();
    const auto kind = g_selected_kind == 0   ? party::ActivityKind::CareerRace
                      : g_selected_kind == 1 ? party::ActivityKind::ArcadeRace
                      : g_selected_kind == 2 ? party::ActivityKind::ArcadeCruise
                                             : party::ActivityKind::ChangeCity;
    if (kind == party::ActivityKind::CareerRace) {
        const auto evts = CityCareerEvents(room, uint8_t(g_selected_city));
        if (!evts.empty()) {
            const auto& chosen = evts[size_t(g_selected_event) % evts.size()];
            party::ProposeActivity(kind, uint8_t(g_selected_city), chosen.event_id, chosen.name, chosen.race_idx);
            return;
        }
        party::PostNotice(Tr("NO SHARED EVENTS", "SEM CORRIDAS LIBERADAS"),
                          Tr("No unlocked Career events available for all party members in this city.\n"
                             "New saves must buy their 1st car in the Garage first.",
                             "Nenhuma corrida de Carreira liberada para todos nesta cidade.\n"
                             "Saves novos precisam comprar o 1o carro na Garagem primeiro."),
                          false);
        return;
    }
    const std::string label = g_selected_kind == 3 ? std::string(Tr("Move to ", "Ir para ")) + kCities[g_selected_city]
                              : g_selected_kind == 2 ? std::string(kCities[g_selected_city]) + " Free Cruise"
                                                     : std::string(kCities[g_selected_city]) + " - " +
                                                           kEvents[g_selected_city][g_selected_event % 3];
    party::ProposeActivity(kind, uint8_t(g_selected_city), uint32_t((g_selected_event % 3) + 1), label);
}

// Launcher-style crimson mosaic title bar (matches src/launcher/ui.cpp Heading/Mosaic).
void DrawMosaicBar(ImDrawList* dl, ImVec2 p, float w, float h, const char* title, const char* right_hint, float u) {
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), kRedDark, 8.0f * u, ImDrawFlags_RoundCornersTop);
    const float cell = 11.0f * u;
    const int cols = int(w / cell);
    const int rows = std::max(1, int(h / cell));
    for (int c = 0; c < cols; ++c) {
        const float fade = float(c) / float(std::max(1, cols - 1));
        if (fade < 0.25f) continue;
        for (int r = 0; r < rows; ++r) {
            const uint32_t hval = uint32_t(c * 73 + r * 31) % 100u;
            if (hval > uint32_t(fade * 80.0f)) continue;
            const uint8_t alpha = uint8_t(std::clamp(fade * 95.0f, 12.0f, 95.0f));
            const ImVec2 a(p.x + float(c) * cell + 1.0f, p.y + float(r) * cell + 1.0f);
            dl->AddRectFilled(a, ImVec2(a.x + cell - 2.0f, a.y + cell - 2.0f), IM_COL32(250, 163, 33, alpha));
        }
    }
    dl->AddLine(ImVec2(p.x, p.y + h), ImVec2(p.x + w, p.y + h), kAmber, 2.0f * u);
    const float hsize = 13.5f * u;
    const float hw = (right_hint && *right_hint) ? BodyFont()->CalcTextSizeA(hsize, 1e9f, 0, right_hint).x : 0.0f;
    float tsize = 24.0f * u;
    const float max_tw = std::max(60.0f * u, w - hw - (hw > 0.0f ? 48.0f : 32.0f) * u);
    const float raw_tw = HeadingFont()->CalcTextSizeA(tsize, 1e9f, 0, title).x;
    if (raw_tw > max_tw && raw_tw > 1.0f) {
        tsize = std::max(14.0f * u, tsize * (max_tw / raw_tw));
    }
    dl->AddText(HeadingFont(), tsize, ImVec2(p.x + 18.0f * u, p.y + (h - tsize) * 0.5f), kText, title);
    if (right_hint && *right_hint) {
        dl->AddText(BodyFont(), hsize, ImVec2(p.x + w - hw - 16.0f * u, p.y + (h - hsize) * 0.5f), kDim, right_hint);
    }
}

void DrawPill(ImDrawList* dl, ImVec2 at, const char* text, ImU32 bg, ImU32 fg, float u, float& out_w) {
    const float fs = 12.0f * u;
    const ImVec2 ts = StrongFont()->CalcTextSizeA(fs, 1e9f, 0, text);
    const float pw = ts.x + 12.0f * u;
    const float ph = ts.y + 5.0f * u;
    dl->AddRectFilled(at, ImVec2(at.x + pw, at.y + ph), bg, 4.0f * u);
    dl->AddText(StrongFont(), fs, ImVec2(at.x + 6.0f * u, at.y + 2.5f * u), fg, text);
    out_w = pw;
}

bool DrawLauncherButton(const char* id, ImVec2 size, const char* label, bool primary, bool focused, float u) {
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##btn", size);
    const bool hovered = ImGui::IsItemHovered();
    const bool lit = hovered || focused;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 fill = primary ? (lit ? IM_COL32(255, 184, 64, 255) : kAmber) : (lit ? kCardHover : kCard);
    const ImU32 border = primary ? kAmber : (lit ? kLineLit : kLine);
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), fill, 6.0f * u);
    dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), border, 6.0f * u, 0, lit ? 1.5f * u : 1.0f);
    const float fs = 15.0f * u;
    const ImVec2 ts = StrongFont()->CalcTextSizeA(fs, 1e9f, 0, label);
    dl->AddText(StrongFont(), fs, ImVec2(p.x + (size.x - ts.x) * 0.5f, p.y + (size.y - ts.y) * 0.5f),
                primary ? kDarkText : (lit ? kAmber : kText), label);
    ImGui::PopID();
    return clicked;
}

int DrawSelectorRow(const char* id, float w, const char* label, const char* value, bool focused, float u) {
    ImGui::PushID(id);
    const float h = 38.0f * u;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##sel", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    const bool lit = hovered || focused;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), lit ? kCardHover : kCard, 5.0f * u);
    if (lit) dl->AddRectFilled(p, ImVec2(p.x + 3.5f * u, p.y + h), kAmber, 5.0f * u, ImDrawFlags_RoundCornersLeft);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), lit ? kLineLit : kLine, 5.0f * u);

    const float fs = 15.0f * u;
    dl->AddText(BodyFont(), fs, ImVec2(p.x + 14.0f * u, p.y + (h - fs) * 0.5f), lit ? kText : kDim, label);
    const std::string val = std::string("<  ") + value + "  >";
    const float vw = StrongFont()->CalcTextSizeA(fs, 1e9f, 0, val.c_str()).x;
    dl->AddText(StrongFont(), fs, ImVec2(p.x + w - vw - 14.0f * u, p.y + (h - fs) * 0.5f), lit ? kAmber : kText,
                val.c_str());
    ImGui::PopID();
    if (!clicked) return 0;
    const float mx = ImGui::GetIO().MousePos.x;
    return mx < p.x + w * 0.72f ? -1 : 1;
}

bool DrawToggleRow(const char* id, float w, const char* label, bool on, bool focused, float u) {
    ImGui::PushID(id);
    const float h = 38.0f * u;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##tog", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    const bool lit = hovered || focused;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), lit ? kCardHover : kCard, 5.0f * u);
    if (lit) dl->AddRectFilled(p, ImVec2(p.x + 3.5f * u, p.y + h), kAmber, 5.0f * u, ImDrawFlags_RoundCornersLeft);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), lit ? kLineLit : kLine, 5.0f * u);

    const float fs = 15.0f * u;
    dl->AddText(BodyFont(), fs, ImVec2(p.x + 14.0f * u, p.y + (h - fs) * 0.5f), lit ? kText : kDim, label);

    const float tw = 40.0f * u, th = 20.0f * u;
    const ImVec2 tp(p.x + w - tw - 14.0f * u, p.y + (h - th) * 0.5f);
    dl->AddRectFilled(tp, ImVec2(tp.x + tw, tp.y + th), on ? kAmber : IM_COL32(55, 55, 62, 255), th * 0.5f);
    const float kx = on ? (tp.x + tw - th * 0.5f) : (tp.x + th * 0.5f);
    dl->AddCircleFilled(ImVec2(kx, tp.y + th * 0.5f), th * 0.38f, on ? kDarkText : kText);
    ImGui::PopID();
    return clicked;
}

void DrawMemberCard(ImDrawList* dl, ImVec2 p, float w, unsigned slot, const party::Room& room, float u) {
    const float h = 38.0f * u;
    const auto& m = room.members[slot];
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), kCard, 5.0f * u);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), kLine, 5.0f * u);
    const ImU32 dot = m.presence == party::Presence::Driving  ? kGreen
                      : m.presence == party::Presence::Garage ? kAmber
                                                              : kDim;
    dl->AddCircleFilled(ImVec2(p.x + 14.0f * u, p.y + h * 0.5f), 4.5f * u, dot);

    char title[48];
    std::snprintf(title, sizeof(title), "Player %u%s", slot + 1, slot == room.local ? Tr(" (You)", " (Voce)") : "");
    const float fs = 15.0f * u;
    dl->AddText(StrongFont(), fs, ImVec2(p.x + 28.0f * u, p.y + (h - fs) * 0.5f), kText, title);

    float px = p.x + 28.0f * u + StrongFont()->CalcTextSizeA(fs, 1e9f, 0, title).x + 10.0f * u;
    if (slot == 0) {
        float pw = 0;
        DrawPill(dl, ImVec2(px, p.y + 9.0f * u), "HOST", kRed, kText, u, pw);
        px += pw + 6.0f * u;
    }
    if (slot == room.city_authority) {
        float pw = 0;
        DrawPill(dl, ImVec2(px, p.y + 9.0f * u), Tr("AUTHORITY", "AUTORIDADE"), kAmberSoft, kAmber, u, pw);
    }

    char status[80];
    if (m.rtt_ms > 0)
        std::snprintf(status, sizeof(status), "%s  •  %s  •  %ums", Name(m.presence), CityName(m.city),
                      unsigned(m.rtt_ms));
    else
        std::snprintf(status, sizeof(status), "%s  •  %s", Name(m.presence), CityName(m.city));
    const float sw = BodyFont()->CalcTextSizeA(14.0f * u, 1e9f, 0, status).x;
    dl->AddText(BodyFont(), 14.0f * u, ImVec2(p.x + w - sw - 14.0f * u, p.y + (h - 14.0f * u) * 0.5f), kDim, status);
}

void DrawConsentToast(const party::Room& room, float u) {
    if (!room.proposal.active || room.proposal.committed) return;
    const ImGuiIO& io = ImGui::GetIO();
    const float w = 410.0f * u;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - w - 22.0f * u, 22.0f * u), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * u);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(kBg));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(kLineLit));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
    if (ImGui::Begin("##party_consent_overlay", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        const float hh = 36.0f * u;
        char hdr[48];
        std::snprintf(hdr, sizeof(hdr), "%s #%u", Tr("PARTY CONSENT", "CONFIRMACAO DA PARTY"), room.proposal.id);
        DrawMosaicBar(dl, p, w, hh, hdr, "LB+A / F1", u);

        ImGui::SetCursorPos(ImVec2(16.0f * u, hh + 12.0f * u));
        ImGui::BeginGroup();
        ImGui::PushFont(StrongFont());
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kText), "P%u: %s - %s", unsigned(room.proposal.proposer + 1),
                           Name(room.proposal.kind), room.proposal.event_name.data());
        ImGui::PopFont();

        ImGui::PushFont(BodyFont());
        for (unsigned i = 0; i < room.members.size(); ++i) {
            if (room.members[i].presence == party::Presence::Empty) continue;
            const auto v = room.proposal.votes[i];
            const ImU32 col = v == party::Vote::Accepted ? kGreen : v == party::Vote::Declined ? kRed : kDim;
            if (i > 0) ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(col), "[P%u: %s]", i + 1, Name(v));
        }
        ImGui::PopFont();

        if (room.proposal.votes[room.local] == party::Vote::Pending) {
            ImGui::Dummy(ImVec2(0, 4.0f * u));
            const float bw = (w - 42.0f * u) * 0.5f;
            if (DrawLauncherButton("toast_ok", ImVec2(bw, 34.0f * u), Tr("ACCEPT  [LB+A / F1]", "ACEITAR  [LB+A / F1]"),
                                   true, false, u))
                party::VoteProposal(room.proposal.id, true);
            ImGui::SameLine(0, 10.0f * u);
            if (DrawLauncherButton("toast_no", ImVec2(bw, 34.0f * u),
                                   Tr("DECLINE  [LB+B / F2]", "RECUSAR  [LB+B / F2]"), false, false, u))
                party::VoteProposal(room.proposal.id, false);
        }
        ImGui::Dummy(ImVec2(0, 10.0f * u));
        ImGui::EndGroup();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

void LaunchParty() {
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) return;
    constexpr std::wstring_view join = L"--party-join=";
    for (int i = 1; i < count; ++i) {
        const std::wstring_view arg(args[i]);
        if (arg == L"--party-host") {
            party::Host(app::Get().bind_ip);
            break;
        }
        if (arg.starts_with(join)) {
            const auto address = arg.substr(join.size());
            if (address.find_first_not_of(L"0123456789.") == std::wstring_view::npos)
                party::Join(std::string(address.begin(), address.end()));
            else
                party::Join({});
            break;
        }
    }
    LocalFree(args);
}

}  // namespace

void Init() {
    const auto& configured = app::Get().join_ip;
    if (configured.size() < g_host_address.size())
        std::snprintf(g_host_address.data(), g_host_address.size(), "%s", configured.c_str());
    LaunchParty();
}

void LoadFonts() {
    const float u = Unit(float(app::CachedOutput().height));
    static const ImWchar kLetters[] = {0x20, 0xFF, 0x2013, 0x2026, 0};
    auto add = [&](std::span<const unsigned char> data, float size) {
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data.data()), int(data.size()),
                                                          std::round(size * u), &cfg, kLetters);
    };
    g_body = add(fonts::Medium(), 15.0f);
    g_strong = add(fonts::SemiBold(), 15.0f);
    g_heading = add(fonts::CondensedBoldItalic(), 24.0f);
}

void DrawNoticeToast(float u) {
    std::array<char, 64> title{};
    std::array<char, 128> detail{};
    bool positive = true;
    if (!party::CurrentNotice(title, detail, positive)) return;
    const ImGuiIO& io = ImGui::GetIO();
    const float w = 410.0f * u;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - w - 22.0f * u, 22.0f * u), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * u);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(kBg));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(positive ? kGreen : kAmber));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
    if (ImGui::Begin("##party_notice_toast", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        const float hh = 34.0f * u;
        const float pad = 16.0f * u;
        DrawMosaicBar(dl, p, w, hh, title.data(), "CO-OP", u);
        ImGui::SetCursorPos(ImVec2(pad, hh + 12.0f * u));
        ImGui::PushFont(StrongFont());
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(positive ? kGreen : kText));
        ImGui::PushTextWrapPos(w - pad);
        ImGui::TextUnformatted(detail.data());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(w - pad * 2.0f, 10.0f * u));
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

void DrawWaitBanner(float u) {
    const party::WaitStatus w = party::CurrentWaitStatus();
    if (!w.active) return;

    const ImGuiIO& io = ImGui::GetIO();
    const float width = 390.0f * u;
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - width) * 0.5f, 22.0f * u), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * u);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(kBg));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(kAmber));

    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                                        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize;
    if (ImGui::Begin("##mc3_wait_banner", nullptr, kFlags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetWindowPos();
        const float hh = 34.0f * u;
        char title[64];
        if (w.launching) {
            std::snprintf(title, sizeof(title), "%s", Tr("ALL PLAYERS READY!", "TODOS PRONTOS!"));
        } else {
            std::snprintf(title, sizeof(title), Tr("WAITING FOR PLAYERS (%u/%u)", "AGUARDANDO JOGADORES (%u/%u)"),
                          unsigned(w.ready), unsigned(w.total));
        }
        char tag[24];
        std::snprintf(tag, sizeof(tag), w.launching ? "SYNC" : "%us", unsigned(w.seconds_left));
        DrawMosaicBar(dl, pos, width, hh, title, tag, u);

        const float pad = 12.0f * u;
        ImGui::SetCursorPos(ImVec2(pad, hh + 9.0f * u));
        ImGui::PushFont(BodyFont());
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(w.launching ? kGreen : kDim));
        ImGui::PushTextWrapPos(width - pad);
        ImGui::TextUnformatted(w.launching ? Tr("Starting synchronized intro & 3-2-1 countdown...",
                                                "Iniciando cutscene e contagem sincronizada...")
                                           : Tr("Race paused until everyone finishes loading...",
                                                "Corrida pausada ate todos terminarem o loading..."));
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(width - pad * 2.0f, 10.0f * u));
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

void DrawOverlay() {
    const ImGuiIO& io = ImGui::GetIO();
    const float u = Unit(io.DisplaySize.y);
    const party::Room room = party::Snapshot();
    DrawWaitBanner(u);
    DrawConsentToast(room, u);
    if (!room.proposal.active || room.proposal.committed) DrawNoticeToast(u);

    if (!g_open) return;
    const float w = std::min(640.0f * u, io.DisplaySize.x - 32.0f * u);
    const float pad = 18.0f * u;
    const float inner = w - pad * 2.0f;
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - w) * 0.5f, 44.0f * u), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(w, 0.0f), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * u);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(kBg));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(kLine));

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize;
    if (ImGui::Begin("##mc3_party_launcher_panel", &g_open, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const float hh = 46.0f * u;
        DrawMosaicBar(dl, win_pos, w, hh,
                      g_tab == 0 ? "PARTY  //  MULTIPLAYER"
                                 : (g_tab == kSandboxTab ? "SANDBOX  //  DEV & MODS"
                                                         : Tr("RECLUB 3  //  SETTINGS", "RECLUB 3  //  CONFIGURACOES")),
                      "F10 / LB+RB", u);

        // Launcher-styled horizontal tab strip (Party + Video/Graphics/Effects/etc.).
        ImGui::SetCursorPos(ImVec2(pad, hh + 10.0f * u));
        ImGui::BeginGroup();
        {
            const ImVec2 strip_pos = ImGui::GetCursorScreenPos();
            const float th = 28.0f * u;
            float tx = strip_pos.x;
            float ty = strip_pos.y;
            ImFont* sf = StrongFont();
            const float fsz = 12.5f * u;
            for (int t = 0; t < kTotalTabs; ++t) {
                const char* name = (t == kSandboxTab) ? "Sandbox" : panel_settings::TabName(t, IsPt());
                const ImVec2 ts = sf->CalcTextSizeA(fsz, FLT_MAX, 0.0f, name);
                const float tw = ts.x + 18.0f * u;
                if (tx + tw > strip_pos.x + inner + 1.0f) {
                    tx = strip_pos.x;
                    ty += th + 5.0f * u;
                }
                ImGui::SetCursorScreenPos(ImVec2(tx, ty));
                ImGui::PushID(1000 + t);
                if (ImGui::InvisibleButton("##tab", ImVec2(tw, th))) {
                    g_tab = t;
                    g_focus_row = 0;
                }
                const bool hov = ImGui::IsItemHovered();
                ImGui::PopID();
                const bool cur = (g_tab == t);
                dl->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + tw, ty + th),
                                  cur ? kAmberSoft : (hov ? kCardHover : kCard), 5.0f * u);
                dl->AddRect(ImVec2(tx, ty), ImVec2(tx + tw, ty + th), cur ? kAmber : kLine, 5.0f * u, 0,
                            cur ? 1.4f * u : 1.0f);
                dl->AddText(sf, fsz, ImVec2(tx + 9.0f * u, ty + (th - ts.y) * 0.5f), cur ? kAmber : kText, name);
                tx += tw + 6.0f * u;
            }
            ImGui::SetCursorScreenPos(ImVec2(strip_pos.x, ty + th + 10.0f * u));
        }

        if (g_tab == kSandboxTab) {
            const bool unlock = sandbox::g_unlock_all.load(std::memory_order_relaxed);
            if (DrawToggleRow(
                    "sb_unlock", inner,
                    Tr("Unlock all cars, bikes, parts & cities", "Desbloquear todos os carros, pecas e cidades"),
                    unlock, g_focus_row == 0, u)) {
                sandbox::g_unlock_all.store(!unlock, std::memory_order_relaxed);
            }
            ImGui::Dummy(ImVec2(0, 8.0f * u));
            const float half = (inner - 10.0f * u) * 0.5f;
            if (DrawLauncherButton("sb_cash", ImVec2(half, 40.0f * u), Tr("+$1,000,000 CASH", "+$1.000.000 DINHEIRO"),
                                   true, g_focus_row == 1, u)) {
                sandbox::RequestCash(1000000);
            }
            ImGui::SameLine(0, 10.0f * u);
            if (DrawLauncherButton("sb_garage", ImVec2(half, 40.0f * u), Tr("GO TO GARAGE NOW", "IR PARA GARAGEM"),
                                   false, g_focus_row == 2, u)) {
                sandbox::RequestGarage();
                g_open = false;
            }
            ImGui::Dummy(ImVec2(0, 8.0f * u));
            const bool photo = free_camera::g_photo_cam.load(std::memory_order_relaxed);
            if (DrawToggleRow("sb_photocam", inner, Tr("Photo Free Cam [F7]", "Camera Livre / Foto [F7]"), photo,
                              g_focus_row == 3, u)) {
                free_camera::g_photo_cam.store(!photo, std::memory_order_relaxed);
                if (!photo) g_open = false;
            }
            ImGui::Dummy(ImVec2(0, 4.0f * u));
            const bool hide_hud = free_camera::g_hide_hud.load(std::memory_order_relaxed);
            if (DrawToggleRow("sb_hidehud", inner, Tr("Hide In-Game HUD [H]", "Ocultar HUD do Jogo [H]"), hide_hud,
                              g_focus_row == 4, u)) {
                free_camera::g_hide_hud.store(!hide_hud, std::memory_order_relaxed);
            }
            ImGui::Dummy(ImVec2(0, 10.0f * u));
            ImGui::PushFont(BodyFont());
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(kDim));
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + inner);
            ImGui::TextUnformatted(
                Tr("Free Cam: WASD move  |  E/Space up, Q/Ctrl down  |  Mouse/Arrows/R-Stick look  |  Shift fast, Alt "
                   "slow  |  H hide HUD  |  F7 exit.",
                   "Camera Livre: WASD mover  |  E/Espaco subir, Q/Ctrl descer  |  Mouse/Setas/R-Stick olhar  |  Shift "
                   "rapido, Alt lento  |  H ocultar HUD  |  F7 sair."));
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
            ImGui::PopFont();
        } else if (g_tab > 0) {
            const float max_h = std::min(430.0f * u, io.DisplaySize.y * 0.58f);
            g_settings_rows =
                panel_settings::DrawPage(g_tab, inner, max_h, g_focus_row, u, IsPt(), BodyFont(), StrongFont());
            ImGui::Dummy(ImVec2(0, 8.0f * u));
            if (DrawLauncherButton(
                    "close_cfg", ImVec2(inner, 36.0f * u),
                    Tr("CLOSE  [F10 / B]   |   LT / RT: SWITCH TAB", "FECHAR  [F10 / B]   |   LT / RT: TROCAR ABA"),
                    false, false, u))
                g_open = false;
            ImGui::Dummy(ImVec2(0, 14.0f * u));
            ImGui::EndGroup();
            ImGui::End();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(2);
            return;
        }

        // Status header pill.
        const bool active = room.state == party::State::Hosting || room.state == party::State::Joined;
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        float pw = 0;
        DrawPill(dl, sp, Name(room.state), active ? kAmberSoft : kCard, active ? kAmber : kDim, u, pw);
        ImGui::Dummy(ImVec2(inner, 26.0f * u));

        if (active) {
            for (unsigned i = 0; i < room.players.size(); ++i) {
                if (room.players[i] == party::Presence::Empty) continue;
                DrawMemberCard(dl, ImGui::GetCursorScreenPos(), inner, i, room, u);
                ImGui::Dummy(ImVec2(inner, 44.0f * u));
            }

            ImGui::Dummy(ImVec2(0, 4.0f * u));
            if (int d = DrawSelectorRow("act_kind", inner, Tr("Activity", "Atividade"), Kinds()[g_selected_kind],
                                        g_focus_row == 0, u))
                g_selected_kind = (g_selected_kind + d + 4) % 4;
            ImGui::Dummy(ImVec2(0, 6.0f * u));
            if (int d = DrawSelectorRow("act_city", inner, Tr("City", "Cidade"), kCities[g_selected_city],
                                        g_focus_row == 1, u))
                g_selected_city = (g_selected_city + d + 4) % 4;
            if (g_selected_kind < 2) {
                ImGui::Dummy(ImVec2(0, 6.0f * u));
                const auto live_evts = g_selected_kind == 0 ? CityCareerEvents(room, uint8_t(g_selected_city))
                                                            : std::vector<PartyCareerOption>{};
                const int evt_count = g_selected_kind == 0 ? std::max(1, int(live_evts.size())) : 3;
                if (g_selected_event >= evt_count) g_selected_event = 0;
                const std::string evt_label =
                    g_selected_kind == 0
                        ? (live_evts.empty()
                               ? std::string(Tr("(No shared events - buy 1st car)", "(Sem eventos - compre 1o carro)"))
                               : FormatCareerEventLabel(live_evts[size_t(g_selected_event)]))
                        : std::string(kEvents[g_selected_city][g_selected_event]);
                if (int d = DrawSelectorRow("act_evt", inner, Tr("Event", "Evento"), evt_label.c_str(),
                                            g_focus_row == 2, u))
                    g_selected_event = (g_selected_event + d + evt_count) % evt_count;
            }
            ImGui::Dummy(ImVec2(0, 10.0f * u));
            if (DrawLauncherButton("propose", ImVec2(inner, 40.0f * u),
                                   Tr("PROPOSE TO PARTY  (UNANIMOUS CONSENT)", "PROPOR PARA A PARTY  (CONSENTIMENTO)"),
                                   true, g_focus_row == 3, u))
                ProposeCurrent();

            if (room.state == party::State::Hosting && room.race_settings.is_career != 0 &&
                room.race_settings.mode > 1) {
                ImGui::Dummy(ImVec2(0, 6.0f * u));
                if (DrawLauncherButton(
                        "ret_career_cruise", ImVec2(inner, 36.0f * u),
                        Tr("RETURN TO CAREER CRUISE (ALL PLAYERS)", "VOLTAR A CARREIRA LIVRE (TODOS JOGADORES)"), false,
                        g_focus_row == 6, u)) {
                    const uint8_t cur_city =
                        room.members[room.local].city < 4 ? room.members[room.local].city : room.race_settings.city;
                    party::IssueCareerCommand(party::CareerCmdKind::ReturnToCity, cur_city, 0, "Career Cruise", -1);
                    g_open = false;
                }
            }

            ImGui::Dummy(ImVec2(0, 10.0f * u));
            party::Options opts = party::GetOptions();
            bool changed = false;
            if (DrawToggleRow("opt_gar", inner, Tr("Street garage doors", "Portas de garagem na rua"),
                              opts.street_garage, g_focus_row == 4, u)) {
                opts.street_garage = !opts.street_garage;
                changed = true;
            }
            ImGui::Dummy(ImVec2(0, 6.0f * u));
            if (DrawToggleRow("opt_npc", inner,
                              Tr("Shared traffic, pedestrians & rivals", "Trafego, pedestres e rivais compartilhados"),
                              opts.shared_npcs, g_focus_row == 5, u)) {
                opts.shared_npcs = !opts.shared_npcs;
                changed = true;
            }
            if (changed) party::SetOptions(opts);

            ImGui::Dummy(ImVec2(0, 12.0f * u));
            const float half = (inner - 10.0f * u) * 0.5f;
            if (DrawLauncherButton("leave", ImVec2(half, 36.0f * u), Tr("LEAVE PARTY", "SAIR DA PARTY"), false, false,
                                   u))
                party::Leave();
            ImGui::SameLine(0, 10.0f * u);
            if (DrawLauncherButton("close", ImVec2(half, 36.0f * u), Tr("CLOSE  [F10 / B]", "FECHAR  [F10 / B]"), false,
                                   false, u))
                g_open = false;
        } else {
            ImGui::PushFont(BodyFont());
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::ColorConvertU32ToFloat4(kCard));
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(kText));
            ImGui::SetNextItemWidth(inner);
            ImGui::InputTextWithHint("##host_ip", Tr("Host IPv4 (e.g. 127.0.0.1)", "IPv4 do Host (ex: 127.0.0.1)"),
                                     g_host_address.data(), g_host_address.size());
            ImGui::PopStyleColor(2);
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(0, 10.0f * u));

            const float half = (inner - 10.0f * u) * 0.5f;
            if (DrawLauncherButton("host", ImVec2(half, 40.0f * u), Tr("HOST PARTY", "CRIAR PARTY"), true,
                                   g_focus_row == 0, u))
                party::Host(app::Get().bind_ip);
            ImGui::SameLine(0, 10.0f * u);
            if (DrawLauncherButton("join", ImVec2(half, 40.0f * u), Tr("JOIN PARTY", "ENTRAR NA PARTY"), false,
                                   g_focus_row == 1, u))
                party::Join(g_host_address.data());

            ImGui::Dummy(ImVec2(0, 10.0f * u));
            party::Options opts = party::GetOptions();
            bool changed = false;
            if (DrawToggleRow("opt_gar2", inner, Tr("Street garage doors", "Portas de garagem na rua"),
                              opts.street_garage, g_focus_row == 2, u)) {
                opts.street_garage = !opts.street_garage;
                changed = true;
            }
            ImGui::Dummy(ImVec2(0, 6.0f * u));
            if (DrawToggleRow("opt_npc2", inner,
                              Tr("Shared traffic, pedestrians & rivals", "Trafego, pedestres e rivais compartilhados"),
                              opts.shared_npcs, g_focus_row == 3, u)) {
                opts.shared_npcs = !opts.shared_npcs;
                changed = true;
            }
            if (changed) party::SetOptions(opts);
        }

        ImGui::Dummy(ImVec2(0, 14.0f * u));
        ImGui::EndGroup();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

void Pad(input::Pad& pad) {
    const bool lb = pad.analog[5] > 0;
    const bool rb = pad.analog[4] > 0;
    const bool lt = pad.analog[6] > 64;
    const bool rt = pad.analog[7] > 64;
    const bool a = pad.analog[0] > 0;
    const bool b = pad.analog[1] > 0;
    const bool up = (pad.buttons & 0x0001) != 0;
    const bool down = (pad.buttons & 0x0002) != 0;
    const bool left = (pad.buttons & 0x0004) != 0;
    const bool right = (pad.buttons & 0x0008) != 0;

    // LB + RB toggles our Launcher-styled F10 panel directly from the controller.
    const bool combo = lb && rb;
    if (combo && !g_prev_combo) g_open = !g_open;
    g_prev_combo = combo;

    // Live consent shortcuts while driving: LB+A accepts, LB+B declines.
    const party::Room room = party::Snapshot();
    if (!g_open && room.proposal.active && !room.proposal.committed &&
        room.proposal.votes[room.local] == party::Vote::Pending) {
        if (lb && a && !g_prev_a) {
            party::VoteProposal(room.proposal.id, true);
            pad.analog[0] = 0;
        } else if (lb && b && !g_prev_b) {
            party::VoteProposal(room.proposal.id, false);
            pad.analog[1] = 0;
        }
    }

    if (g_open) {
        if (lt && !g_prev_lt) {
            g_tab = (g_tab + kTotalTabs - 1) % kTotalTabs;
            g_focus_row = 0;
        } else if (rt && !g_prev_rt) {
            g_tab = (g_tab + 1) % kTotalTabs;
            g_focus_row = 0;
        }

        const int delta = (right && !g_prev_right) ? 1 : (left && !g_prev_left) ? -1 : 0;
        if (g_tab == kSandboxTab) {
            if (up && !g_prev_up) g_focus_row = (g_focus_row + 4) % 5;
            if (down && !g_prev_down) g_focus_row = (g_focus_row + 1) % 5;
            if (a && !g_prev_a) {
                if (g_focus_row == 0) {
                    const bool cur = sandbox::g_unlock_all.load(std::memory_order_relaxed);
                    sandbox::g_unlock_all.store(!cur, std::memory_order_relaxed);
                } else if (g_focus_row == 1) {
                    sandbox::RequestCash(1000000);
                } else if (g_focus_row == 2) {
                    sandbox::RequestGarage();
                    g_open = false;
                } else if (g_focus_row == 3) {
                    const bool cur = free_camera::g_photo_cam.load(std::memory_order_relaxed);
                    free_camera::g_photo_cam.store(!cur, std::memory_order_relaxed);
                    if (!cur) g_open = false;
                } else if (g_focus_row == 4) {
                    const bool cur = free_camera::g_hide_hud.load(std::memory_order_relaxed);
                    free_camera::g_hide_hud.store(!cur, std::memory_order_relaxed);
                }
            }
        } else if (g_tab > 0) {
            if (g_settings_rows > 0) {
                if (up && !g_prev_up) g_focus_row = (g_focus_row + g_settings_rows - 1) % g_settings_rows;
                if (down && !g_prev_down) g_focus_row = (g_focus_row + 1) % g_settings_rows;
                if (delta != 0 || (a && !g_prev_a))
                    panel_settings::HandlePadAction(g_tab, g_focus_row, delta, a && !g_prev_a);
            }
        } else {
            const bool active = room.state == party::State::Hosting || room.state == party::State::Joined;
            const bool in_career_race = active && room.state == party::State::Hosting &&
                                        room.race_settings.is_career != 0 && room.race_settings.mode > 1;
            const int max_row = active ? (in_career_race ? 6 : 5) : 3;
            if (up && !g_prev_up) g_focus_row = (g_focus_row + max_row) % (max_row + 1);
            if (down && !g_prev_down) g_focus_row = (g_focus_row + 1) % (max_row + 1);

            if (active) {
                if (delta != 0) {
                    if (g_focus_row == 0) g_selected_kind = (g_selected_kind + delta + 4) % 4;
                    if (g_focus_row == 1) g_selected_city = (g_selected_city + delta + 4) % 4;
                    if (g_focus_row == 2) {
                        const auto live_evts = g_selected_kind == 0 ? CityCareerEvents(room, uint8_t(g_selected_city))
                                                                    : std::vector<PartyCareerOption>{};
                        const int evt_count = g_selected_kind == 0 ? std::max(1, int(live_evts.size())) : 3;
                        g_selected_event = (g_selected_event + delta + evt_count) % evt_count;
                    }
                }
                if (a && !g_prev_a) {
                    if (room.proposal.active && !room.proposal.committed &&
                        room.proposal.votes[room.local] == party::Vote::Pending) {
                        party::VoteProposal(room.proposal.id, true);
                    } else if (g_focus_row == 3) {
                        ProposeCurrent();
                    } else if (g_focus_row == 4 || g_focus_row == 5) {
                        party::Options opts = party::GetOptions();
                        if (g_focus_row == 4) opts.street_garage = !opts.street_garage;
                        if (g_focus_row == 5) opts.shared_npcs = !opts.shared_npcs;
                        party::SetOptions(opts);
                    } else if (g_focus_row == 6 && in_career_race) {
                        const uint8_t cur_city =
                            room.members[room.local].city < 4 ? room.members[room.local].city : room.race_settings.city;
                        party::IssueCareerCommand(party::CareerCmdKind::ReturnToCity, cur_city, 0, "Career Cruise", -1);
                        g_open = false;
                    }
                }
            } else if (a && !g_prev_a) {
                if (g_focus_row == 0) party::Host(app::Get().bind_ip);
                if (g_focus_row == 1) party::Join(g_host_address.data());
                if (g_focus_row == 2 || g_focus_row == 3) {
                    party::Options opts = party::GetOptions();
                    if (g_focus_row == 2) opts.street_garage = !opts.street_garage;
                    if (g_focus_row == 3) opts.shared_npcs = !opts.shared_npcs;
                    party::SetOptions(opts);
                }
            }
        }
        if (b && !g_prev_b) g_open = false;

        pad = input::Pad{.connected = pad.connected};
    }

    g_prev_up = up;
    g_prev_down = down;
    g_prev_left = left;
    g_prev_right = right;
    g_prev_a = a;
    g_prev_b = b;
    g_prev_lt = lt;
    g_prev_rt = rt;
}

bool Message(uint32_t msg, uintptr_t wp) {
    // Replace the SDK's legacy F10 panel with our Launcher-styled Party panel.
    if (msg == WM_SYSKEYUP && wp == VK_F10) return true;
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && wp == VK_F10) {
        g_open = !g_open;
        return true;
    }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE && g_open) {
        g_open = false;
        return true;
    }
    if (msg == WM_KEYDOWN) {
        const party::Room room = party::Snapshot();
        if (room.proposal.active && !room.proposal.committed &&
            room.proposal.votes[room.local] == party::Vote::Pending) {
            if (wp == VK_F1) {
                party::VoteProposal(room.proposal.id, true);
                return true;
            }
            if (wp == VK_F2) {
                party::VoteProposal(room.proposal.id, false);
                return true;
            }
        }
    }
    return false;
}

bool Open() { return g_open; }

}  // namespace party_panel
