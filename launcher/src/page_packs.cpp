// page_packs.cpp — v7.4 Mağaza sekmeleri: Modlar | Kaynak paketleri | Shader | Veri paketleri, kaynak Modrinth |
// CurseForge. Modrinth modları eski mağaza kartında kalır (page_store.cpp); diğer her şey burada. Mantık packstore.cpp'de.
#include "app.h"
#include "packstore.h"
#include "modpack_import.h"
#include "sha256.h"
#include "ui_fx.h"
#include "ui_icons.h"

namespace hl {
using namespace hl::ui;
namespace {

PackUi g_p;

struct PTarget {
    std::string mc, loader;
};
PTarget ptarget(const App& a) {
    if (a.cfg.selMc.empty()) return {kHomeMc, "fabric"};
    return {a.cfg.selMc, a.cfg.selLoader};
}

std::string cf_key(const App& a) {
    if (!a.cfg.cfApiKey.empty()) return a.cfg.cfApiKey;
    return cf_builtin_key();
}

std::string fmt_dl(long long n) {
    char b[32];
    if (n >= 1000000) std::snprintf(b, sizeof(b), "%.1fM", static_cast<double>(n) / 1e6);
    else if (n >= 1000) std::snprintf(b, sizeof(b), "%.1fK", static_cast<double>(n) / 1e3);
    else std::snprintf(b, sizeof(b), "%lld", n);
    return b;
}

struct SearchOut {
    std::vector<PackHit> hits;
    int total = 0;
    std::string err;
};

void search(App& a, int offset) {
    const PTarget t = ptarget(a);
    const PackKind k = static_cast<PackKind>(g_p.kind);
    const int src = g_p.source;
    const std::string q = g_p.query, key = cf_key(a);
    g_p.lastSent = q + "|" + t.mc + "|" + t.loader + "|" + std::to_string(g_p.kind) + "|" + std::to_string(src) + "|" + std::to_string(offset);
    auto out = std::make_shared<SearchOut>();
    g_p.job.start("Mağaza arama",
                  [=](Job&) {
                      if (src == 1) {
                          const HttpResult r = http_get(cf_search_url(k, q, t.mc, t.loader, offset), {"x-api-key: " + key, "Accept: application/json"});
                          if (!r.ok()) return out->err = "CurseForge: " + (r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err), false;
                          return cf_parse_search(r.body, t.mc, out->hits, out->total, out->err);
                      }
                      const HttpResult r = http_get(pack_search_url(k, q, t.mc, offset));
                      if (!r.ok()) return out->err = "Modrinth: " + (r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err), false;
                      Json j;
                      if (!json_parse(r.body, j, &out->err)) return false;
                      for (const Json& h : j["hits"].a) {
                          PackHit p;
                          p.id = h["project_id"].str();
                          p.title = h["title"].str(h["slug"].str());
                          p.desc = h["description"].str();
                          p.author = h["author"].str();
                          p.downloads = static_cast<long long>(h["downloads"].num());
                          p.url = "https://modrinth.com/" + std::string(pack_kind_modrinth(k)) + "/" + h["slug"].str();
                          if (!p.id.empty()) out->hits.push_back(p);
                      }
                      out->total = static_cast<int>(j["total_hits"].num(static_cast<double>(out->hits.size())));
                      return true;
                  },
                  [out, offset](bool ok) {
                      g_p.err = ok ? "" : out->err;
                      if (!ok) return;
                      if (offset == 0) g_p.hits.clear();
                      g_p.hits.insert(g_p.hits.end(), out->hits.begin(), out->hits.end());
                      g_p.total = out->total;
                  });
}

void install(App& a, const PackHit& h) {
    if (a.job.busy()) return;
    const PTarget t = ptarget(a);
    const PackKind k = static_cast<PackKind>(g_p.kind);
    const auto worlds = pack_worlds(P(active_target(a.cfg).gameDir));
    const std::string world = k == PackKind::DataPack && g_p.world < static_cast<int>(worlds.size()) ? worlds[static_cast<std::size_t>(g_p.world)] : "";
    if (k == PackKind::DataPack && world.empty()) return a.add("Veri paketi için önce bir dünya seç (bu kategoride dünya yok: oyunda bir dünya oluştur).");
    const fs::path dir = pack_dest_dir(k, P(active_target(a.cfg).gameDir), a.user_dir(), world);
    const int src = g_p.source;
    const std::string key = cf_key(a);
    auto name = std::make_shared<std::string>();
    auto sha256 = std::make_shared<std::string>();
    auto err = std::make_shared<std::string>();
    a.job.start(T("Mağazadan kuruluyor"),
                [=](Job& j) {
                    PackFileRef f;
                    std::string pin;
                    if (src == 1) {
                        if (h.cfFileId <= 0) return *err = "bu Minecraft sürümü için CurseForge dosyası yok", false;
                        const HttpResult r = http_get(cf_file_url(h.id, h.cfFileId), {"x-api-key: " + key, "Accept: application/json"});
                        if (!r.ok()) return *err = "CurseForge: HTTP " + std::to_string(r.status), false;
                        if (!cf_parse_file(r.body, f, *err)) return false;
                        if (!pack_safe_cf(k, f, *err)) return false;
                        pin = "forgecdn.net";
                    } else {
                        const HttpResult r = http_get(pack_versions_url(k, h.id, t.mc));
                        if (!r.ok()) return *err = "Modrinth: HTTP " + std::to_string(r.status), false;
                        if (!pack_pick_version(k, r.body, t.mc, f, *err) || !pack_safe_modrinth(k, f, *err)) return false;
                        pin = "modrinth.com";
                    }
                    j.stage("İndiriliyor: " + f.name);
                    if (!pack_fetch({}, f, dir, pin, &j, *err)) return false;
                    *name = f.name;
                    *sha256 = sha256_file(dir / P(f.name));
                    return true;
                },
                [&a, h, k, dir, name, sha256, err, src](bool ok) {
                    if (!ok && *err == "manual") {
                        a.add("Yazar bu dosyanın başka uygulamalarca indirilmesini kapatmış. Proje sayfası açılıyor: " + h.url);
                        std::string e;
                        if (!h.url.empty()) open_in_browser(h.url, e);
                        return;
                    }
                    if (!ok) return a.add("Kurulamadı (" + h.title + "): " + *err);
                    if (k == PackKind::Mod && src == 1 && !sha256->empty()) {  // CF'nin SHA-1'iyle doğrulandı
                        std::string s = *sha256;
                        for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        if (!a.approved().count(s)) a.cfg.approvedMods.push_back(s), config_save(a.cfg);
                        a.modsScanned = false;
                    }
                    a.add("Kuruldu: " + h.title + " -> " + U(dir / P(*name)) +
                          (k == PackKind::ResourcePack ? " (oyunda Seçenekler > Kaynak Paketleri)" :
                           k == PackKind::Shader       ? " (oyunda Video Ayarları > Shader Paketleri, Iris gerekir)" :
                           k == PackKind::DataPack     ? " (dünya yeniden açılınca etkin)" : ""));
                });
}

} // namespace

// Mağaza başlığı: sekme ve kaynak seçicisi. true dönerse eski Modrinth mod kartı çizilir.
bool store_tabs(App& a) {
    const char* kindsT[4] = {T("Modlar"), T("Kaynak paketleri"), T("Shader"), T("Veri paketleri")};
    static const Icon kIcons[] = {Icon::Mods, Icon::Appearance, Icon::Sun, Icon::Folder};
    fx::segmented("##magazatur", kindsT, kIcons, 4, g_p.kind);
    ImGui::SameLine();
    const char* srcs[] = {"Modrinth", "CurseForge"};
    ImGui::SetNextItemWidth(160);
    ImGui::Combo("##magazakaynak", &g_p.source, srcs, 2);
    ImGui::Dummy(ImVec2(0, 4));
    return g_p.kind == 0 && g_p.source == 0;
}

void packs_section(App& a) {
    g_p.job.poll([](const std::string&) {});
    const PTarget t = ptarget(a);
    const PackKind k = static_cast<PackKind>(g_p.kind);
    if (g_p.source == 1 && cf_key(a).empty()) {
        card_begin("##cfanahtar", T("CurseForge"), T("CurseForge'un resmi API'si anahtar ister (ücretsiz). Anahtar yalnızca bu bilgisayarda launcher.json içinde durur."));
        ImGui::TextWrapped("%s", T("console.curseforge.com adresinde ücretsiz hesap aç, API Keys bölümünden anahtarını kopyala ve buraya yapıştır. Modrinth sekmesi anahtarsız çalışır."));
        ImGui::SetNextItemWidth(kCtrlW + 60);
        ImGui::InputTextWithHint("##cfkey", T("CurseForge API anahtarı"), g_p.keyBuf, sizeof(g_p.keyBuf), ImGuiInputTextFlags_Password);
        ImGui::SameLine();
        if (accent_button(T("Kaydet##cfkey"), ImVec2(120, 0)) && g_p.keyBuf[0]) {
            a.cfg.cfApiKey = g_p.keyBuf;
            g_p.keyBuf[0] = 0;
            a.add(config_save(a.cfg) ? "CurseForge anahtarı kaydedildi (launcher.json)." : "launcher.json yazılamadı");
            g_p.lastSent.clear();
        }
        ImGui::SameLine();
        if (ImGui::Button(T("Anahtar al"), ImVec2(120, 0))) {
            std::string e;
            open_in_browser("https://console.curseforge.com/", e);
        }
        card_end();
        return;
    }
    const char* kindsT[4] = {T("Modlar"), T("Kaynak paketleri"), T("Shader"), T("Veri paketleri")};
    const std::string title = std::string(g_p.source == 1 ? "CurseForge" : "Modrinth") + " - " + kindsT[g_p.kind];
    const std::string sub = Ts("Hedef: Minecraft ") + t.mc + ". " +
                            (g_p.source == 1 ? T("Dosyalar CurseForge'un SHA-1 özetiyle doğrulanır.") : T("Dosyalar SHA-512 ile doğrulanır."));
    card_begin("##paketmagaza", title.c_str(), sub.c_str());
    if (k == PackKind::Shader) {
        hint(T("Shader paketleri Iris (Fabric/Quilt) ya da OptiFine ister. Iris yoksa önce kur."));
        ImGui::BeginDisabled(a.job.busy() || loader_is_forge(t.loader));
        if (ImGui::Button(T("Iris'i kur (Modrinth)"), ImVec2(200, 0))) store_install_slug(a, "iris");
        ImGui::EndDisabled();
    }
    if (k == PackKind::DataPack) {
        const auto worlds = pack_worlds(P(active_target(a.cfg).gameDir));
        if (worlds.empty()) {
            ImGui::TextColored(kWarn, "%s", T("Bu kategoride dünya yok. Oyunda bir dünya oluşturunca veri paketi kurabilirsin."));
        } else {
            g_p.world = std::clamp(g_p.world, 0, static_cast<int>(worlds.size()) - 1);
            ImGui::TextUnformatted(T("Dünya:"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(260);
            if (ImGui::BeginCombo("##vpdunya", worlds[static_cast<std::size_t>(g_p.world)].c_str())) {
                for (int i = 0; i < static_cast<int>(worlds.size()); ++i)
                    if (ImGui::Selectable(worlds[static_cast<std::size_t>(i)].c_str(), i == g_p.world)) g_p.world = i;
                ImGui::EndCombo();
            }
        }
    }
    if (k == PackKind::Mod && g_p.source == 1)
        hint(T("CurseForge modlarının bağımlılıkları otomatik kurulmaz. Mod sayfasında Required Dependencies listesine bak."));
    ImGui::SetNextItemWidth(kCtrlW + 120);
    if (ImGui::InputTextWithHint("##paketara", T("Ara"), g_p.query, sizeof(g_p.query))) g_p.editAt = ImGui::GetTime();
    ImGui::SameLine();
    if (g_p.job.busy()) ImGui::TextDisabled("%s", T("Aranıyor..."));
    const std::string key = std::string(g_p.query) + "|" + t.mc + "|" + t.loader + "|" + std::to_string(g_p.kind) + "|" + std::to_string(g_p.source) + "|";
    if (!g_p.job.busy() && g_p.lastSent.compare(0, key.size(), key) != 0 && (g_p.editAt < 0 || ImGui::GetTime() - g_p.editAt > 0.4)) {
        g_p.editAt = -1;
        search(a, 0);
    }
    if (!g_p.err.empty()) ImGui::TextColored(kWarn, "%s", g_p.err.c_str());
    if (g_p.hits.empty() && !g_p.job.busy() && g_p.err.empty()) ImGui::TextDisabled("%s", T("Sonuç yok."));
    for (std::size_t i = 0; i < g_p.hits.size(); ++i) {
        const PackHit& h = g_p.hits[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::Separator();
        ImGui::PushFont(g_font.semi);
        ImGui::TextUnformatted(h.title.c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::TextDisabled("%s  |  %s %s", h.author.c_str(), fmt_dl(h.downloads).c_str(), T("indirme"));
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 110);
        ImGui::BeginDisabled(a.job.busy() || (g_p.source == 1 && h.cfFileId <= 0));
        const bool go = accent_button(T("Kur"), ImVec2(100, 0));
        ImGui::EndDisabled();
        muted_wrapped(h.desc.c_str());
        ImGui::PopID();
        if (go) install(a, h);
    }
    if (static_cast<int>(g_p.hits.size()) < g_p.total) {
        ImGui::BeginDisabled(g_p.job.busy());
        if (ImGui::Button(T("Daha fazla"), ImVec2(160, 0))) search(a, static_cast<int>(g_p.hits.size()));
        ImGui::EndDisabled();
    }
    card_end();
}

} // namespace hl
