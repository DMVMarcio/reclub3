#include "launcher/addons/saves_section.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "common/language.h"
#include "common/paths.h"
#include "common/save_packs.h"
#include "launcher/files.h"
#include "launcher/ui.h"

using namespace launcher::ui;

namespace launcher::saves_section {
namespace {

constexpr float kRow = 60, kGap = 6;

struct State {
    bool dirty = true;
    std::vector<save_packs::Pack> packs;
    std::string selected_pack;
    std::string selected_save;
    char new_name[64]{};
    bool clone_active = false;
    bool confirm_del_pack = false;
    bool confirm_del_save = false;
    std::string notice;
    bool notice_ok = true;
    double notice_until = 0.0;
};
State g;

bool Pt() { return language::g_setting == 9; }

void Notify(const std::string& msg, bool ok = true) {
    g.notice = msg;
    g.notice_ok = ok;
    g.notice_until = ImGui::GetTime() + 5.0;
}

void Refresh() {
    g.packs = save_packs::List();
    g.dirty = false;
    const std::string active = save_packs::ActiveId();
    auto find_pack = [&](const std::string& id) {
        return std::find_if(g.packs.begin(), g.packs.end(), [&](const auto& p) { return p.id == id; });
    };
    if (find_pack(g.selected_pack) == g.packs.end()) g.selected_pack = active;
    if (auto it = find_pack(g.selected_pack); it != g.packs.end()) {
        auto sit =
            std::find_if(it->saves.begin(), it->saves.end(), [&](const auto& s) { return s.id == g.selected_save; });
        if (sit == it->saves.end()) g.selected_save = it->saves.empty() ? "" : it->saves.front().id;
    } else {
        g.selected_save.clear();
    }
}

const save_packs::Pack* SelectedPack() {
    for (const auto& p : g.packs)
        if (p.id == g.selected_pack) return &p;
    return g.packs.empty() ? nullptr : &g.packs.front();
}

const save_packs::SaveEntry* SelectedSave(const save_packs::Pack* pack) {
    if (!pack) return nullptr;
    for (const auto& s : pack->saves)
        if (s.id == g.selected_save) return &s;
    return nullptr;
}

void DrawPacksList(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const std::string active = save_packs::ActiveId();

    Write(list, kTab, {from.x + S(4), from.y}, Paint(kText), Pt() ? "Pacotes de Saves" : "Save Packs");
    const float list_top = from.y + S(32);
    const float create_h = S(96);
    const float foot_h = S(96);
    const float list_h = std::max(S(120), size.y - S(32) - create_h - foot_h - S(16));

    ImGui::SetCursorScreenPos({from.x, list_top});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        "##save_packs", {size.x, list_h}, ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float whole = float(g.packs.size()) * S(kRow + kGap) + S(4);
    Scroll(std::max(whole - list_h, 0.0f));
    const float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);

    for (size_t i = 0; i < g.packs.size(); ++i) {
        const auto& p = g.packs[i];
        ImGui::PushID(int(i));
        ImGui::SetNextItemAllowOverlap();
        const ImVec2 pos{from.x, top + float(i) * S(kRow + kGap)};
        Area a = Touch("##pk", pos, {size.x, S(kRow)});
        const bool sel = (p.id == g.selected_pack);
        const bool is_active = (p.id == active);
        const float lit = Ease(a.id, a.Lit() ? 1.0f : sel ? 0.55f : 0.0f, 16);
        const float y = (a.from.y + a.to.y) / 2;
        list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
        if (sel) list->AddRectFilled({a.from.x, y - S(15)}, {a.from.x + S(3), y + S(15)}, Paint(kAmber), S(2));

        const std::string title = p.id.empty() ? (Pt() ? "Padrão (hdd)" : "Default (hdd)") : p.name;
        const std::string sub = std::to_string(p.saves.size()) +
                                (p.saves.size() == 1 ? " save  \xC2\xB7  " : " saves  \xC2\xB7  ") +
                                Bytes(p.total_bytes);
        WriteLine(list, kStrong, {a.from.x + S(18), y - S(10)}, Paint(kText), title, size.x - S(130));
        WriteLine(list, kSmall, {a.from.x + S(18), y + S(11)}, Paint(kDim), sub, size.x - S(130));
        Focus(list, a, S(8));
        if (a.clicked || a.focused) {
            if (g.selected_pack != p.id) {
                g.selected_pack = p.id;
                g.selected_save = p.saves.empty() ? "" : p.saves.front().id;
                g.confirm_del_pack = false;
                g.confirm_del_save = false;
            }
        }

        // Active radio button on the right
        Area r = Touch("##act", {a.to.x - S(108), y - S(16)}, S(96, 32));
        const float on = Ease(r.id + 1, is_active ? 1.0f : 0.0f);
        const ImVec2 dot{r.to.x - S(12), y};
        list->AddCircle(dot, S(8), Paint(is_active ? kAmber : kFaint), 24, S(2));
        if (on > 0.02f) list->AddCircleFilled(dot, S(4.5f) * on, Paint(kAmber), 24);
        const std::string act_lbl = is_active ? (Pt() ? "Ativo" : "Active") : (Pt() ? "Usar" : "Use");
        WriteLine(list, kSmall, {r.from.x + S(6), y}, Paint(is_active ? kAmber : kDim), act_lbl, S(68));
        Focus(list, r, S(6));
        if (r.clicked && !is_active) {
            save_packs::SetActive(p.id);
            Notify(Pt() ? "Pacote ativo alterado para: " + title : "Active pack set to: " + title);
        }
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos({from.x, top + whole});
    ImGui::Dummy({1, 1});
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // New pack box
    const float create_y = list_top + list_h + S(8);
    Panel(list, {from.x, create_y}, {size.x, create_h});
    Write(list, kSmall, {from.x + S(14), create_y + S(10)}, Paint(kDim),
          Pt() ? "Novo pacote de saves" : "Create new save pack");

    ImGui::SetCursorScreenPos({from.x + S(14), create_y + S(32)});
    ImGui::PushItemWidth(size.x - S(148));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Paint({0.07f, 0.07f, 0.09f, 1.0f}));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, S(6));
    ImGui::InputTextWithHint("##new_pack_name", Pt() ? "Nome do pacote..." : "Pack name...", g.new_name,
                             sizeof(g.new_name));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopItemWidth();

    if (Button("##create_pack", {from.x + size.x - S(124), create_y + S(29)}, {S(110), S(32)},
               Pt() ? "Criar" : "Create", Look::Main)) {
        std::string created;
        const std::string nm = g.new_name[0] ? std::string(g.new_name) : (Pt() ? "Novo Pacote" : "New Pack");
        if (save_packs::CreatePack(nm, g.clone_active, created)) {
            g.new_name[0] = '\0';
            g.selected_pack = created;
            g.dirty = true;
            Notify(Pt() ? "Pacote criado: " + created : "Created pack: " + created);
        } else {
            Notify(Pt() ? "Falha ao criar pacote." : "Failed to create pack.", false);
        }
    }

    ImGui::SetCursorScreenPos({from.x + S(14), create_y + S(66)});
    ImGui::Checkbox(Pt() ? "Clonar saves do pacote ativo" : "Clone saves from active pack", &g.clone_active);

    // Pack import / export / open / delete buttons
    const float by = create_y + create_h + S(8);
    const float half = (size.x - S(10)) / 2;
    const auto* sp = SelectedPack();
    if (Button("##imp_pack", {from.x, by}, {half, S(38)}, Pt() ? "Importar pacote (.zip)" : "Import pack (.zip)",
               Look::Plain)) {
        for (const auto& zp : files::Choose(files::Kind::Zip)) {
            std::string created;
            if (save_packs::ImportPackZip(zp, "", created)) {
                g.selected_pack = created;
                g.dirty = true;
                Notify(Pt() ? "Pacote importado: " + created : "Imported pack: " + created);
            } else {
                Notify(Pt() ? "ZIP não contém saves de MC3 válidos." : "ZIP has no valid MC3 saves.", false);
            }
        }
    }
    if (Button("##exp_pack", {from.x + half + S(10), by}, {half, S(38)},
               Pt() ? "Exportar pacote (.zip)" : "Export pack (.zip)", Look::Plain, sp && !sp->saves.empty())) {
        const std::wstring def_name = paths::From((sp->id.empty() ? "ReClub3_Saves" : sp->id) + ".zip").wstring();
        if (auto out = files::SaveZip(def_name); !out.empty()) {
            if (save_packs::ExportPackZip(sp->id, out))
                Notify(Pt() ? "Pacote exportado com sucesso!" : "Pack exported successfully!");
            else
                Notify(Pt() ? "Erro ao exportar pacote." : "Failed to export pack.", false);
        }
    }
    const float by2 = by + S(46);
    if (Button("##open_pack", {from.x, by2}, {half, S(38)}, Pt() ? "Abrir pasta" : "Open folder", Look::Plain,
               sp != nullptr)) {
        files::Show(sp->root);
    }
    const bool can_del = sp && !sp->id.empty();
    if (Button("##del_pack", {from.x + half + S(10), by2}, {half, S(38)},
               g.confirm_del_pack ? (Pt() ? "Confirmar exclusão?" : "Confirm delete?")
                                  : (Pt() ? "Excluir pacote" : "Delete pack"),
               g.confirm_del_pack ? Look::Main : Look::Plain, can_del)) {
        if (!g.confirm_del_pack) {
            g.confirm_del_pack = true;
        } else {
            const std::string id = sp->id;
            g.confirm_del_pack = false;
            if (save_packs::DeletePack(id)) {
                g.selected_pack.clear();
                g.dirty = true;
                Notify(Pt() ? "Pacote excluído." : "Pack deleted.");
            }
        }
    }
}

void DrawIndividualSaves(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    const auto* sp = SelectedPack();
    const float x = from.x + S(20), wide = size.x - S(40);
    const std::string pack_title = !sp ? "" : (sp->id.empty() ? (Pt() ? "Padrão (hdd)" : "Default (hdd)") : sp->name);
    Write(list, kTab, {x, from.y + S(18)}, Paint(kText),
          (Pt() ? "Saves individuais — " : "Individual Saves — ") + pack_title, wide);

    const float list_top = from.y + S(52);
    const float foot_h = S(128);
    const float list_h = std::max(S(100), size.y - S(64) - foot_h);

    if (!sp || sp->saves.empty()) {
        Write(list, kBody, {x, list_top + S(12)}, Paint(kDim),
              Pt() ? "Nenhum save neste pacote ainda. Importe um save (.zip ou pasta) ou jogue com este pacote ativo."
                   : "No saves in this pack yet. Import a save (.zip or folder) or play with this pack active.",
              wide);
    } else {
        ImGui::SetCursorScreenPos({x, list_top});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::BeginChild(
            "##ind_saves", {wide, list_h}, ImGuiChildFlags_NavFlattened,
            ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        const float whole = float(sp->saves.size()) * S(56 + kGap) + S(4);
        Scroll(std::max(whole - list_h, 0.0f));
        const float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);

        for (size_t i = 0; i < sp->saves.size(); ++i) {
            const auto& s = sp->saves[i];
            ImGui::PushID(s.id.c_str());
            const ImVec2 pos{x, top + float(i) * S(56 + kGap)};
            Area a = Touch("##sv", pos, {wide, S(56)});
            const bool sel = (s.id == g.selected_save);
            const float lit = Ease(a.id, a.Lit() ? 1.0f : sel ? 0.55f : 0.0f, 16);
            const float y = (a.from.y + a.to.y) / 2;
            list->AddRectFilled(a.from, a.to, Paint(Mix({0.09f, 0.09f, 0.11f, 0.9f}, kPanelHover, lit)), S(7));
            if (sel) list->AddRectFilled({a.from.x, y - S(14)}, {a.from.x + S(3), y + S(14)}, Paint(kAmber), S(2));

            WriteLine(list, kStrong, {a.from.x + S(14), y - S(9)}, Paint(kText), s.name, wide - S(28));
            const std::string meta =
                s.id + "  \xC2\xB7  " + Bytes(s.bytes) + (s.modified.empty() ? "" : ("  \xC2\xB7  " + s.modified));
            WriteLine(list, kSmall, {a.from.x + S(14), y + S(11)}, Paint(kDim), meta, wide - S(28));
            Focus(list, a, S(7));
            if (a.clicked || a.focused) {
                if (g.selected_save != s.id) g.confirm_del_save = false;
                g.selected_save = s.id;
            }
            ImGui::PopID();
        }
        ImGui::SetCursorScreenPos({x, top + whole});
        ImGui::Dummy({1, 1});
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }

    const auto* ss = SelectedSave(sp);
    const float by = from.y + size.y - foot_h + S(4);
    const float half = (wide - S(10)) / 2;

    if (Button("##imp_save_zip", {x, by}, {half, S(36)}, Pt() ? "Importar save (.zip)" : "Import save (.zip)",
               Look::Plain, sp != nullptr)) {
        int total = 0;
        for (const auto& p : files::Choose(files::Kind::Zip)) {
            int n = 0;
            if (save_packs::ImportSaveIntoPack(sp->id, p, n)) total += n;
        }
        if (total > 0) {
            g.dirty = true;
            Notify(Pt() ? std::to_string(total) + " save(s) importado(s)!"
                        : std::to_string(total) + " save(s) imported!");
        } else {
            Notify(Pt() ? "Nenhum save válido encontrado." : "No valid saves found.", false);
        }
    }
    if (Button("##exp_save_zip", {x + half + S(10), by}, {half, S(36)},
               Pt() ? "Exportar save (.zip)" : "Export save (.zip)", Look::Plain, sp && ss)) {
        const std::wstring def_name = paths::From(ss->name + ".zip").wstring();
        if (auto out = files::SaveZip(def_name); !out.empty()) {
            if (save_packs::ExportSaveZip(sp->id, ss->id, out))
                Notify(Pt() ? "Save exportado: " + ss->name : "Exported save: " + ss->name);
            else
                Notify(Pt() ? "Falha ao exportar save." : "Failed to export save.", false);
        }
    }

    const float by2 = by + S(44);
    const std::string active = save_packs::ActiveId();
    const bool can_copy_active = sp && ss && sp->id != active;
    if (Button("##copy_to_act", {x, by2}, {half, S(36)},
               can_copy_active ? (Pt() ? "Copiar p/ ativo" : "Copy to active")
                               : (Pt() ? "Importar pasta" : "Import folder"),
               Look::Plain, sp != nullptr)) {
        if (can_copy_active) {
            if (save_packs::CopySaveToPack(sp->id, ss->id, active)) {
                g.dirty = true;
                Notify(Pt() ? "Save copiado para o pacote ativo!" : "Save copied to active pack!");
            }
        } else {
            int total = 0;
            for (const auto& dir : files::Choose(files::Kind::Folder)) {
                int n = 0;
                if (save_packs::ImportSaveIntoPack(sp->id, dir, n)) total += n;
            }
            if (total > 0) {
                g.dirty = true;
                Notify(Pt() ? std::to_string(total) + " save(s) importado(s)!"
                            : std::to_string(total) + " save(s) imported!");
            }
        }
    }
    if (Button("##del_save", {x + half + S(10), by2}, {half, S(36)},
               g.confirm_del_save ? (Pt() ? "Confirmar?" : "Confirm?") : (Pt() ? "Excluir save" : "Delete save"),
               g.confirm_del_save ? Look::Main : Look::Plain, sp && ss)) {
        if (!g.confirm_del_save) {
            g.confirm_del_save = true;
        } else {
            const std::string sid = ss->id;
            g.confirm_del_save = false;
            if (save_packs::DeleteSave(sp->id, sid)) {
                g.selected_save.clear();
                g.dirty = true;
                Notify(Pt() ? "Save excluído." : "Save deleted.");
            }
        }
    }

    if (!g.notice.empty() && ImGui::GetTime() < g.notice_until) {
        const ImVec4 col = g.notice_ok ? ImVec4{0.35f, 0.85f, 0.48f, 1.0f} : kRed;
        WriteLine(list, kSmall, {x, from.y + size.y - S(16)}, Paint(col), g.notice, wide);
    }
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    if (g.dirty) Refresh();
    const float left_w = std::min(S(560), size.x * 0.48f);
    DrawPacksList(from, {left_w, size.y});
    DrawIndividualSaves({from.x + left_w + S(18), from.y}, {size.x - left_w - S(18), size.y});
}

bool Take(const std::filesystem::path& dropped) {
    std::string ext = paths::Utf8(dropped.extension());
    for (char& c : ext) c = char(std::tolower(uint8_t(c)));
    if (ext != ".zip" || !save_packs::LooksLikeSaveZip(dropped)) return false;
    std::string created;
    if (save_packs::ImportPackZip(dropped, "", created)) {
        g.selected_pack = created;
        g.dirty = true;
        Notify(Pt() ? "Pacote de saves importado: " + created : "Save pack imported: " + created);
        return true;
    }
    return false;
}

}  // namespace launcher::saves_section
