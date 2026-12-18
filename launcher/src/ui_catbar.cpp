// ui_catbar.cpp — v4.0 Ana Ekran kategori çubuğu: kategori hapları, "+" ile ekleme, sağ tıkla ad değiştir / taşı / sil.
// Geçiş yalnızca launcher.json'daki etkin kategoriyi değiştirir (dosya taşınmaz). Oyun açıkken çubuk kilitlidir.
#include "app.h"
#include "engine_inst.h"
#include "mrpack.h"
#include "ui_fx.h"
#include "ui_icons.h"
#include "ui_shell.h"

namespace hl {
using namespace hl::ui;

namespace {

struct CatUi {
    char        name[32] = {0};
    std::string editId;      // ad değiştirilen kategori ("" = yeni kategori)
    std::string removeId;    // silme onayı bekleyen kategori
    bool        openEdit = false, openRemove = false;
};
CatUi g_cat;

// Hap: cam zemin, seçiliyse vurgu dolgusu. Sağ tık bağlam menüsünü açar.
bool pill(const char* label, bool selected, bool& rightClick) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 ts = ImGui::CalcTextSize(label);
    const ImVec2 size(ts.x + 34, 34), p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(label, size);
    rightClick = ImGui::IsItemClicked(ImGuiMouseButton_Right);
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float t = fx::tween(ImGui::GetItemID(), selected ? 1.f : hov ? 0.45f : 0.f);
    const float lift = fx::tween(ImGui::GetItemID() + 1, hov ? 1.f : 0.f, 18.f);  // v5.1: hover'da 1 px yükselme
    const ImVec2 o(p.x, p.y - lift), q(p.x + size.x, p.y + size.y - lift);
    if (lift > 0.01f) fx::shadow(dl, o, q, 17.f, lift * 0.5f);
    fx::glass(dl, o, q, 17.f, t * 0.6f, selected ? with_alpha(kAccent, (kLight ? 0.30f : 0.26f) + 0.1f * t) : with_alpha(kCard, 0.9f));
    if (selected) dl->AddRectFilled(ImVec2(o.x + 14, q.y - 3), ImVec2(q.x - 14, q.y - 1), ImGui::GetColorU32(kLight ? kAccentInk : kAccentHi), 1.f);
    fx::focus_ring(dl, o, q, 17.f);
    const ImVec4 tc = selected ? (kLight ? kAccentInk : kText) : mix(kMuted, kText, t);
    dl->AddText(ImVec2(o.x + 17, o.y + (size.y - ts.y) * 0.5f), ImGui::GetColorU32(tc), label);
    return pressed;
}

} // namespace

void category_switch(App& a, const std::string& id) {
    const Category* p = category_find(a.cfg, id);
    if (!p || id == a.cfg.activeCategory) return;
    const Category k = *p;
    category_apply(a.cfg, k.id);
    config_save(a.cfg);
    shell_pulse();  // v5.1: kategori içeriği 150 ms'de solarak gelir
    a.modsScanned = false, a.viaLoaded = false;
    a.render.load(a.render_path());
    a.eng.load(a.eng_path());
    a.add("Kategori: " + k.name + " (" + (a.cfg.selMc.empty() ? std::string(kHomeMc) : a.cfg.selMc) + ", " +
          std::to_string(a.cfg.xmxMb) + " MB)");
}

namespace {
void switch_to(App& a, const Category& k) { category_switch(a, k.id); }

void edit_popup(App& a) {
    const char* title = T("Kategori adı##katad");
    if (g_cat.openEdit) ImGui::OpenPopup(title), g_cat.openEdit = false;
    ImGui::SetNextWindowSize(ImVec2(420, 0));
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    ImGui::TextUnformatted(g_cat.editId.empty() ? T("Yeni kategori. Ayarlar etkin kategoriden kopyalanır, mod ve oyun klasörü ayrıdır.")
                                                : T("Kategorinin yeni adı."));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1);
    const bool enter = ImGui::InputText("##katadi", g_cat.name, sizeof(g_cat.name), ImGuiInputTextFlags_EnterReturnsTrue);
    const bool ok = valid_category_name(g_cat.name);
    if (!ok && g_cat.name[0]) ImGui::TextColored(kWarn, "%s", T("1-24 karakter, başta ve sonda boşluk olmadan"));
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::BeginDisabled(!ok);
    const bool save = accent_button(T("Kaydet##katad"), ImVec2(120, 0)) || (enter && ok);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(T("Vazgeç##katad"), ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    if (save) {
        if (g_cat.editId.empty()) {
            const std::string id = category_add(a.cfg, g_cat.name);
            if (id.empty()) a.add(std::string("Kategori eklenemedi (en fazla ") + std::to_string(kMaxCategories) + ")");
            else if (Category* k = category_find(a.cfg, id)) {
                category_seed_game_dir(P(a.cfg.gameDir), category_root(a.cfg, id) / "game");
                a.add("Kategori eklendi: " + k->name + " (" + U(category_root(a.cfg, id)) + ")");
                switch_to(a, *k);
            }
        } else if (category_rename(a.cfg, g_cat.editId, g_cat.name)) {
            a.add(std::string("Kategori adı: ") + g_cat.name);
        }
        config_save(a.cfg);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void remove_popup(App& a) {
    const char* title = T("Kategoriyi sil##katsil");
    if (g_cat.openRemove) ImGui::OpenPopup(title), g_cat.openRemove = false;
    ImGui::SetNextWindowSize(ImVec2(460, 0));
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    const Category* k = category_find(a.cfg, g_cat.removeId);
    if (!k) {
        ImGui::CloseCurrentPopup();
        return ImGui::EndPopup();
    }
    ImGui::TextWrapped("%s: %s", T("Silinecek kategori"), k->name.c_str());
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("%s", T("Yalnızca listeden kaldırılır. Modlar ve dünyalar diskte kalır, klasörü elle silebilirsin."));
    ImGui::PopTextWrapPos();
    if (!k->legacy) muted_wrapped(U(category_root(a.cfg, k->id)).c_str());
    ImGui::Dummy(ImVec2(0, 4));
    if (accent_button(T("Sil##katsil"), ImVec2(120, 0))) {
        const std::string name = k->name;
        if (category_remove(a.cfg, g_cat.removeId)) {
            config_save(a.cfg);
            a.modsScanned = false, a.viaLoaded = false;
            a.render.load(a.render_path());
            a.eng.load(a.eng_path());
            a.add("Kategori silindi: " + name);
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Vazgeç##katsil"), ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// v4.0 ".mrpack Dışa Aktar": etkin kategori Zalith/PojavLauncher (Android) ve Prism/Modrinth App için paketlenir.
void export_mrpack(App& a) {
    if (a.job.busy()) return;
    auto r = std::make_shared<PackResult>();
    const PackPost post = [](const std::string& url, const std::string& body, std::string& resp) {
        const HttpResult h = http_post(url, body, "application/json");
        if (!h.ok()) return false;
        resp = h.body;
        return true;
    };
    a.job.start(T("Kategori .mrpack olarak dışa aktarılıyor"),
                [c = a.cfg, dir = category_mods_dir(a.cfg), post, r](Job& j) { return mrpack_export(c, dir, post, j, *r); },
                [&a, r](bool ok) {
                    if (!ok) return a.add("Dışa aktarma başarısız: " + r->err);
                    a.add("Paket hazır: " + U(r->out) + " (" + std::to_string(r->remote) + " mod Modrinth'ten indirilecek, " +
                          std::to_string(r->local) + " mod ve " + std::to_string(r->overrides) + " ayar dosyası pakette)");
                    if (!open_folder(r->out.parent_path())) a.add("Klasör açılamadı: " + U(r->out.parent_path()));
                });
}

} // namespace

void category_bar(App& a) {
    const bool locked = a.watch.running() > 0 || a.job.busy();
    ImGui::BeginDisabled(locked);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));
    const float maxX = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    std::string menuId;
    for (std::size_t i = 0; i < a.cfg.categories.size(); ++i) {
        const Category k = a.cfg.categories[i];  // kopya: menü listeyi değiştirebilir
        const float w = ImGui::CalcTextSize(k.name.c_str()).x + 34;
        if (i > 0) {
            ImGui::SameLine();
            if (ImGui::GetCursorScreenPos().x + w + 42 > maxX) ImGui::NewLine();
        }
        ImGui::PushID(k.id.c_str());
        bool rc = false;
        if (pill(k.name.c_str(), k.id == a.cfg.activeCategory, rc)) switch_to(a, k);
        if (rc) menuId = k.id;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("%s", T("Sağ tık: ad değiştir, taşı, sil"));
        ImGui::PopID();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(static_cast<int>(a.cfg.categories.size()) >= kMaxCategories);
    if (fx::button("##katekle", ImVec2(34, 34), false, Icon::Plus)) {
        g_cat.editId.clear(), g_cat.name[0] = 0, g_cat.openEdit = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Kategori ekle"));
    ImGui::SameLine();
    if (fx::button("##katmrpack", ImVec2(34, 34), false, Icon::Download)) export_mrpack(a);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T(".mrpack Dışa Aktar: seçili kategoriyi Zalith ya da PojavLauncher (Android) için paketler"));
    ImGui::SameLine();
    if (fx::button("##katimport", ImVec2(34, 34), false, Icon::Folder)) ImGui::OpenPopup("##katimpmenu");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("İçe aktar: .mrpack, CurseForge .zip ya da başka launcher'dan taşı"));
    if (ImGui::BeginPopup("##katimpmenu")) {
        if (ImGui::MenuItem(T("Modpack dosyası (.mrpack / .zip)"))) import_pick_file(a);
        if (ImGui::MenuItem(T("Başka launcher'dan taşı (Prism, CurseForge, Modrinth App, resmi)"))) import_open_migrate(a);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();

    static std::string ctxId;
    if (!menuId.empty()) ctxId = menuId, ImGui::OpenPopup("##katmenu");
    if (ImGui::BeginPopup("##katmenu")) {
        if (const Category* k = category_find(a.cfg, ctxId)) {
            ImGui::TextDisabled("%s", k->name.c_str());
            ImGui::Separator();
            if (ImGui::MenuItem(T("Yeniden adlandır"))) {
                g_cat.editId = k->id, g_cat.openEdit = true;
                std::snprintf(g_cat.name, sizeof(g_cat.name), "%s", k->name.c_str());
            }
            if (ImGui::MenuItem(T("Sola taşı")) && category_move(a.cfg, ctxId, -1)) config_save(a.cfg);
            if (ImGui::MenuItem(T("Sağa taşı")) && category_move(a.cfg, ctxId, +1)) config_save(a.cfg);
            if (ImGui::MenuItem(T(".mrpack Dışa Aktar"))) {
                if (ctxId != a.cfg.activeCategory) category_switch(a, ctxId);
                export_mrpack(a);
            }
            if (ImGui::MenuItem(T("Katalog için Paketle"))) packwiz_open(a, ctxId);
            if (ImGui::MenuItem(T("Sil"), nullptr, false, a.cfg.categories.size() > 1)) g_cat.removeId = ctxId, g_cat.openRemove = true;
        }
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    edit_popup(a);
    remove_popup(a);
    packwiz_popup(a);
    import_popup(a);
    if (a.watch.running() > 0) ImGui::TextDisabled("%s", T("Oyun açıkken kategori değiştirilemez."));
}

} // namespace hl
