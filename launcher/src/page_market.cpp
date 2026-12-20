// page_market.cpp — v4.1 Katalog Pazarı sayfası: paket kartları, etiket/sürüm filtresi, arama ve tek tıkla kurulum.
// Mantık catalog.cpp / catalog_install.cpp'de; burada yalnızca arayüz ve Job'lar. Oyun açıkken sayfa hiçbir şey
// çizmez ve ağa çıkmaz; Kur düğmeleri kapalıdır (0 FPS).
#include "app.h"
#include "benchcard.h"
#include "catalog.h"
#include "gfx_select.h"
#include "ui_fx.h"
#include "ui_icons.h"

namespace hl {
using namespace hl::ui;
namespace {

constexpr double kRefreshSec = 600.0;  // index en fazla 10 dakikada bir çekilir
constexpr float  kCardH = 104.f;

struct MarketUi {
    CatalogIndex idx;
    bool         loaded = false, fromCache = false;
    std::string  err;
    double       fetchedAt = -1e9;
    char         query[64] = {0};
    int          tag = 0, mc = 0, sort = 0;  // tag/mc: 0 = tümü
    Job          job;                        // yalnızca index çekme
    // Onay penceresi
    bool         openConfirm = false;
    CatalogEntry sel;
    CatalogPack  pack;
    std::string  raw, updateId;  // updateId: güncellenen kategori ("" = yeni kurulum)
    // v7.7 "Senin GPU'nda kaç FPS?": bu bilgisayarın ölçümleri (bench/*.json), en çok 20 saniyede bir okunur.
    double                   mineAt = -1e9;
    std::string              myKey, myGpu;
    std::vector<FpsMine>     mine;
    std::vector<BenchResult> mineBench;  // mine ile aynı sırada: paylaşım kodu için
    std::vector<std::string> mineFile;   // ölçüm dosyasının adı (paylaşıldı mı?)
    std::string              shared;     // data_file("fps-paylasilan.txt"): paylaşılan dosya adları, satır satır
};
MarketUi g_m;

// v7.7: kategori oyun klasörlerindeki en yeni geçerli F9 ölçümü (en az 30 saniye, yazılımsal çizici değil).
bool latest_bench(const fs::path& gameDir, BenchResult& out, std::string& file) {
    const auto files = bench_new_files(gameDir, "");
    for (auto it = files.rbegin(); it != files.rend(); ++it) {
        std::string text, err;
        BenchResult r;
        if (!read_text(*it, text) || !bench_parse(text, r, err)) continue;
        const std::string key = catalog_gpu_key(r.gpu);
        if (r.avgFps <= 0 || r.seconds < 30 || key.size() < 3 || catalog_gpu_software(key)) continue;
        out = r, file = U(it->filename());
        return true;
    }
    return false;
}

void refresh_mine(const App& a) {
    if (ImGui::GetTime() - g_m.mineAt < 20.0) return;
    g_m.mineAt = ImGui::GetTime();
    g_m.mine.clear(), g_m.mineBench.clear(), g_m.mineFile.clear(), g_m.myKey.clear(), g_m.myGpu.clear();
    std::string newest;
    for (const auto& k : a.cfg.categories) {
        BenchResult r;
        std::string file;
        if (k.legacy || !latest_bench(category_root(a.cfg, k.id) / "game", r, file)) continue;
        if (file > newest) newest = file, g_m.myGpu = r.gpu;
        if (k.catalogId.empty() || k.catalogPending) continue;
        g_m.mine.push_back({k.catalogId, r.avgFps, r.low1Fps});
        g_m.mineBench.push_back(r), g_m.mineFile.push_back(file);
    }
    BenchResult r;
    std::string file;
    if (latest_bench(P(a.cfg.gameDir), r, file) && file > newest) g_m.myGpu = r.gpu;
    GfxProbe probe;  // hiç ölçüm yoksa açılış yoklamasındaki ekran kartı adı
    if (g_m.myGpu.empty() && gfx_probe_ready(probe) && probe.ok() && !probe.software) g_m.myGpu = probe.device;
    g_m.myKey = catalog_gpu_key(g_m.myGpu);
    if (catalog_gpu_software(g_m.myKey)) g_m.myKey.clear(), g_m.myGpu.clear();
    read_text(data_file("fps-paylasilan.txt"), g_m.shared);
}

bool was_shared(const std::string& file) { return g_m.shared.find(file + "\n") != std::string::npos; }

ImVec4 tag_color(const std::string& t) {
    if (t == "pvp") return ImVec4(0.902f, 0.361f, 0.420f, 1);       // yakut
    if (t == "survival") return ImVec4(0.420f, 0.792f, 0.537f, 1);  // zümrüt
    if (t == "smp") return ImVec4(0.643f, 0.502f, 0.941f, 1);       // menekşe
    if (t == "lowend") return ImVec4(0.949f, 0.663f, 0.400f, 1);    // kehribar
    return ImVec4(0.380f, 0.627f, 0.984f, 1);                       // mobil: foton mavisi
}

const char* tag_label(int i) { return i == 0 ? T("Tümü") : catalog_tag_name(kCatalogTags[i - 1]); }

const char* sort_label(int i) {
    switch (i) {
    case 1: return T("En yüksek FPS");
    case 2: return T("En az mod");
    default: return T("En yeni");
    }
}

fs::path cache_file(const App& a) { return P(a.cfg.mcDir) / "photonpulse" / "catalog" / "index.json"; }

void fetch_index(App& a) {
    if (g_m.job.busy()) return;
    auto idx = std::make_shared<CatalogIndex>();
    auto err = std::make_shared<std::string>();
    auto cached = std::make_shared<bool>(false);
    g_m.fetchedAt = ImGui::GetTime();
    g_m.job.start("Katalog", [idx, err, cached, file = cache_file(a)](Job&) { return catalog_fetch_index({}, file, *idx, *cached, *err); },
                  [idx, err, cached](bool ok) {
                      g_m.err = ok ? "" : *err;
                      if (!ok) return;
                      g_m.idx = *idx, g_m.loaded = true, g_m.fromCache = *cached;
                  });
}

const Category* installed_from(const App& a, const std::string& packId) {
    for (const auto& k : a.cfg.categories)
        if (k.catalogId == packId) return &k;
    return nullptr;
}

// Kur / Güncelle: önce yalnızca manifest iner (birkaç KB), sonra onay penceresi açılır.
void fetch_pack(App& a, const CatalogEntry& e, const std::string& updateId) {
    if (a.job.busy()) return;
    auto p = std::make_shared<CatalogPack>();
    auto raw = std::make_shared<std::string>();
    auto err = std::make_shared<std::string>();
    a.job.start(T("Paket manifesti alınıyor"), [e, p, raw, err](Job&) { return catalog_fetch_pack({}, e, *p, *raw, *err); },
                [&a, e, p, raw, err, updateId](bool ok) {
                    if (!ok) return a.add("Paket alınamadı (" + e.name + "): " + *err);
                    g_m.sel = e, g_m.pack = *p, g_m.raw = *raw, g_m.updateId = updateId, g_m.openConfirm = true;
                });
}

// Kategori klasörüne indirir; bitince yarım kurulum işareti kalkar, özetler onaylı listesine eklenir.
void download_into(App& a, const std::string& catId, const CatalogPack& p, const std::string& oldRaw) {
    if (a.job.busy()) return;
    const fs::path mods = category_root(a.cfg, catId) / "mods";
    auto out = std::make_shared<CatalogInstallOut>();
    auto err = std::make_shared<std::string>();
    auto retired = std::make_shared<int>(0);
    a.job.start(T("Katalog paketi kuruluyor"),
                [p, mods, out, err, oldRaw, retired](Job& j) {
                    if (!catalog_download_mods({}, p, mods, &j, *out, *err)) return false;
                    CatalogPack old;
                    std::string e;
                    if (!oldRaw.empty() && catalog_parse_pack(oldRaw, old, e)) *retired = catalog_retire_old(old, p, mods);
                    return true;
                },
                [&a, catId, p, out, err, retired](bool ok) {
                    Category* k = category_find(a.cfg, catId);
                    if (!ok) {
                        a.add("Kurulum tamamlanamadı (" + p.name + "): " + *err + ". Katalog Pazarı'ndan yeniden dene.");
                        return;
                    }
                    for (const auto& s : out->sha256s)
                        if (!a.approved().count(s)) a.cfg.approvedMods.push_back(s);  // Modrinth'te kayıtlı: VirusTotal sorulmaz
                    if (k) k->catalogPending = false;
                    config_save(a.cfg);
                    a.add("Katalog paketi hazır: " + p.name + " (" + std::to_string(out->downloaded) + " mod indirildi, " +
                          std::to_string(out->reused) + " zaten vardı" +
                          (*retired ? ", " + std::to_string(*retired) + " eski mod .ppl_old klasörüne" : std::string()) +
                          "). Dosyalar SHA-512 ve SHA-256 ile doğrulandı.");
                    if (k && a.cfg.activeCategory != catId) category_switch(a, catId);
                });
}

void confirm_install(App& a) {
    const CatalogPack& p = g_m.pack;
    std::string oldRaw;
    std::string id = g_m.updateId;
    if (id.empty()) {
        id = catalog_make_category(a.cfg, p, g_m.sel.sha256);
        if (id.empty()) return a.add(std::string("Kategori açılamadı (en fazla ") + std::to_string(kMaxCategories) + ")");
        category_seed_game_dir(P(a.cfg.homeGameDir), category_root(a.cfg, id) / "game");
        a.add("Katalog kategorisi açıldı: " + p.name + " (Minecraft " + p.mc + ", " + std::to_string(p.xmxMb) + " MB)");
    } else if (Category* k = category_find(a.cfg, id)) {
        read_text(catalog_saved_manifest(a.cfg, id), oldRaw);
        k->catalogSha256 = g_m.sel.sha256, k->catalogPending = true;
    } else {
        return;
    }
    std::error_code ec;
    fs::create_directories(category_root(a.cfg, id), ec);
    if (!write_text(catalog_saved_manifest(a.cfg, id), g_m.raw)) a.add("Manifest kopyası yazılamadı: " + U(category_root(a.cfg, id)));
    config_save(a.cfg);
    download_into(a, id, p, oldRaw);
}

void confirm_popup(App& a) {
    const char* title = T("Katalog paketini kur##katkur");
    if (g_m.openConfirm) ImGui::OpenPopup(title), g_m.openConfirm = false;
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22, 18));  // tema penceresi 0 boşluk kullanır
    const bool open = ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    if (!open) return;
    const CatalogPack& p = g_m.pack;
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted(p.name.c_str());
    ImGui::PopFont();
    ImGui::TextDisabled("%s %s  |  Minecraft %s (%s)  |  %d MB RAM", T("Yapımcı:"), p.author.c_str(), p.mc.c_str(), p.loader.c_str(),
                        p.xmxMb);
    if (!p.description.empty()) muted_wrapped(p.description.c_str());
    long long total = 0;
    for (const auto& m : p.mods) total += m.size;
    ImGui::Text("%d %s, %.1f MB %s", static_cast<int>(p.mods.size()), T("mod"), static_cast<double>(total) / 1048576.0,
                T("indirilecek (yalnızca cdn.modrinth.com)"));
    ImGui::BeginChild("##katmodlar", ImVec2(0, 150), ImGuiChildFlags_Borders);
    for (const auto& m : p.mods) ImGui::TextDisabled("%s", m.file.c_str());
    ImGui::EndChild();
    std::string hud;
    for (const auto& [on, name] : {std::pair<bool, const char*>{p.hudFps, "FPS"}, {p.hudCps, "CPS"}, {p.hudPing, "Ping"}, {p.hudZoom, "Zoom"}})
        if (on) hud += (hud.empty() ? "" : ", ") + std::string(name);
    ImGui::Text("%s %s", T("HUD kutucukları:"), hud.empty() ? "-" : hud.c_str());
    if (!p.quick.empty()) {
        // Başkasının yazdığı komutlar: kurmadan önce görülsün.
        ImGui::TextColored(kWarn, "%s", T("Kısa komutlar (yapımcının yazdığı, kontrol et):"));
        for (const auto& q : p.quick) ImGui::BulletText("%s  %s", q.key.empty() ? "-" : q.key.c_str(), q.cmd.c_str());
    }
    if (g_m.updateId.empty())
        muted_wrapped(T("Yeni bir kategori açılır. Kendi ayarların ve diğer kategorilerin değişmez. HybridEngine OYNA'da otomatik eklenir."));
    else
        muted_wrapped(T("Yalnızca değişen modlar iner. Paketten çıkarılan modlar .ppl_old klasörüne taşınır, ayarların korunur."));
    ImGui::Dummy(ImVec2(0, 4));
    const bool busy = a.job.busy() || a.watch.running() > 0;
    ImGui::BeginDisabled(busy);
    if (accent_button(g_m.updateId.empty() ? T("Kur##katkur") : T("Güncelle##katkur"), ImVec2(140, 0))) {
        confirm_install(a);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(T("Vazgeç##katkur"), ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// Yarıda kalan kurulumlar (ör. bağlantı koptu, launcher kapandı): tamamla ya da listeden kaldır.
void pending_card(App& a) {
    std::vector<Category> pend;
    for (const auto& k : a.cfg.categories)
        if (k.catalogPending) pend.push_back(k);
    if (pend.empty()) return;
    card_begin("##katyarim", T("Yarım kalan kurulum"), T("Bu kategorilerin modları tam inmedi. Tamamla ile yalnızca eksik dosyalar iner."));
    for (const auto& k : pend) {
        ImGui::PushID(k.id.c_str());
        ImGui::TextUnformatted(k.name.c_str());
        ImGui::SameLine();
        ImGui::BeginDisabled(a.job.busy());
        if (ImGui::SmallButton(T("Kurulumu tamamla"))) {
            std::string raw, err;
            CatalogPack p;
            if (read_text(catalog_saved_manifest(a.cfg, k.id), raw) && catalog_parse_pack(raw, p, err)) download_into(a, k.id, p, "");
            else a.add("Paket kopyası okunamadı, kategoriyi silip yeniden kur: " + k.name);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(T("Sil")) && category_remove(a.cfg, k.id)) {
            config_save(a.cfg);
            a.add("Yarım kurulum listeden kaldırıldı (klasör diskte kaldı): " + k.name);
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    card_end();
    ImGui::Dummy(ImVec2(0, 8));
}

void filters(App& a) {
    // Dar pencerede (960 px) kutular alt satıra geçer: sığmayan bir sonraki öğe yeni satırda başlar.
    const float maxX = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        auto next = [&](float w) {
        ImGui::SameLine();
        if (ImGui::GetCursorScreenPos().x + w > maxX) ImGui::NewLine();
    };
    ImGui::SetNextItemWidth(280);
    ImGui::InputTextWithHint("##katara", T("Paket ya da yapımcı ara"), g_m.query, sizeof(g_m.query));
    next(150);
    ImGui::SetNextItemWidth(150);
    if (ImGui::BeginCombo("##katetiket", tag_label(g_m.tag))) {
        for (int i = 0; i <= 5; ++i)
            if (ImGui::Selectable(tag_label(i), g_m.tag == i)) g_m.tag = i;
        ImGui::EndCombo();
    }
    const auto mcs = catalog_mc_list(g_m.idx);
    if (g_m.mc > static_cast<int>(mcs.size())) g_m.mc = 0;
    next(160);
    ImGui::SetNextItemWidth(160);
    if (ImGui::BeginCombo("##katsurum", g_m.mc == 0 ? T("Tüm sürümler") : mcs[g_m.mc - 1].c_str())) {
        if (ImGui::Selectable(T("Tüm sürümler"), g_m.mc == 0)) g_m.mc = 0;
        for (std::size_t i = 0; i < mcs.size(); ++i)
            if (ImGui::Selectable(mcs[i].c_str(), g_m.mc == static_cast<int>(i) + 1)) g_m.mc = static_cast<int>(i) + 1;
        ImGui::EndCombo();
    }
    next(150);
    ImGui::SetNextItemWidth(150);
    if (ImGui::BeginCombo("##katsira", sort_label(g_m.sort))) {
        for (int i = 0; i < 3; ++i)
            if (ImGui::Selectable(sort_label(i), g_m.sort == i)) g_m.sort = i;
        ImGui::EndCombo();
    }
    next(34);
    ImGui::BeginDisabled(g_m.job.busy());
    if (fx::button("##katyenile", ImVec2(34, 0), false, Icon::Refresh)) fetch_index(a);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Listeyi yenile"));
}

void tag_pill(ImDrawList* dl, ImVec2 p, const std::string& tag) {
    const char* name = catalog_tag_name(tag);
    const ImVec2 ts = ImGui::CalcTextSize(name);
    const ImVec4 c = tag_color(tag);
    dl->AddRectFilled(p, ImVec2(p.x + ts.x + 16, p.y + ts.y + 4), ImGui::GetColorU32(with_alpha(c, 0.18f)), 8.f);
    dl->AddRect(p, ImVec2(p.x + ts.x + 16, p.y + ts.y + 4), ImGui::GetColorU32(with_alpha(c, 0.7f)), 8.f);
    dl->AddText(ImVec2(p.x + 8, p.y + 2), ImGui::GetColorU32(readable(c)), name);  // v5.1: açık temada koyulaşır
}

void pack_card(App& a, const CatalogEntry& e, float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushID(e.id.c_str());
    // v5.1 hover yükselmesi: kart 3 px yükselir, gölgesi büyür ve kenarlığı vurguya döner (algı kartın asıl yerinden).
    const ImVec2 base = ImGui::GetCursorScreenPos();
    const bool hov = ImGui::IsMouseHoveringRect(base, ImVec2(base.x + w, base.y + kCardH - 8)) &&
                     ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const float h = fx::tween(ImGui::GetID("##kalk"), hov ? 1.f : 0.f, 18.f);
    const ImVec2 p(base.x, base.y - 3.f * h), q(p.x + w, p.y + kCardH - 8);
    fx::shadow(dl, p, q, 18.f, 0.2f + 0.8f * h);
    fx::glass(dl, p, q, 18.f, h * 0.5f);
    // Metin, sağdaki düğmenin altına taşmasın (dar pencere): düğme sütununun solunda kırpılır.
    ImGui::PushClipRect(p, ImVec2(q.x - 156, q.y), true);
    ImGui::SetCursorScreenPos(ImVec2(p.x + 18, p.y + 12));
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted(e.name.c_str());
    const float nameW = ImGui::GetItemRectSize().x;
    ImGui::PopFont();
    tag_pill(dl, ImVec2(p.x + 30 + nameW, p.y + 13), e.tag);
    ImGui::SetCursorScreenPos(ImVec2(p.x + 18, p.y + 40));
    ImGui::TextDisabled("%s %s  |  Minecraft %s (%s)  |  %d %s  |  %s", T("Yapımcı:"), e.author.c_str(), e.mc.c_str(), e.loader.c_str(),
                        e.mods, T("mod"), e.updated.c_str());
    ImGui::SetCursorScreenPos(ImVec2(p.x + 18, p.y + 64));
    if (e.broken) ImGui::TextColored(kWarn, "%s", T("Bozuk: bir mod Modrinth'ten kaldırılmış, kurulamaz."));
    else {
        // v7.7: önce "senin GPU'nda", sonra yapımcının ölçümü (aynı satırda, sığmayan kısım kırpılır)
        const FpsEstimate est = catalog_fps_estimate(g_m.idx, e, g_m.myKey, g_m.mine);
        if (est.kind != FpsEstimate::None) {
            char line[160];
            if (est.kind == FpsEstimate::Own) std::snprintf(line, sizeof(line), "%s ~%.0f FPS", T("Senin ölçümün:"), est.avg);
            else if (est.kind == FpsEstimate::Same)
                std::snprintf(line, sizeof(line), "%s ~%.0f FPS  (%d %s)", T("Senin GPU'nda:"), est.avg, est.n, T("kişi ölçtü"));
            else std::snprintf(line, sizeof(line), "%s ~%.0f FPS  (%s)", T("Senin GPU'nda:"), est.avg, T("tahmin"));
            ImGui::TextColored(kLight ? kAccentInk : kAccentHi, "%s", line);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", est.kind == FpsEstimate::Own    ? T("Bu paketle bu bilgisayarda aldığın son F9 ölçümü.")
                                        : est.kind == FpsEstimate::Same ? T("Aynı ekran kartıyla ölçen oyuncuların medyanı. Oyun tarzına ve ayarlara göre değişir.")
                                                                        : T("Bu pakette başka kartların ölçümü, ikinizin de ölçüldüğü diğer paketlerdeki farka göre ölçeklendi. Kaba tahmindir."));
            ImGui::SameLine(0, 14);
        }
        if (e.bench.any())
            ImGui::TextDisabled("%s %.0f FPS  |  %s %.0f FPS  |  %s  (%s)", T("Ortalama"), e.bench.avgFps, T("%1 düşük"), e.bench.low1Fps,
                                e.bench.gpu.c_str(), T("yapımcı ölçümü"));
        else if (est.kind == FpsEstimate::None) ImGui::TextDisabled("%s", T("Benchmark bilgisi yok"));
    }
    ImGui::PopClipRect();

    const Category* k = installed_from(a, e.id);
    const bool update = k && !k->catalogPending && k->catalogSha256 != e.sha256;
    const bool busy = a.job.busy() || a.watch.running() > 0;
    ImGui::SetCursorScreenPos(ImVec2(q.x - 140, p.y + (kCardH - 8) * 0.5f - 17));
    ImGui::BeginDisabled(busy || e.broken || (k && !update));
    if (update) {
        if (fx::button(T("Güncelle"), ImVec2(122, 34), true, Icon::Refresh)) fetch_pack(a, e, k->id);
    } else if (k) {
        fx::button(T("Kurulu"), ImVec2(122, 34), false, Icon::Check);
    } else if (fx::button(T("Kur"), ImVec2(122, 34), true, Icon::Download)) {
        fetch_pack(a, e, "");
    }
    ImGui::EndDisabled();
    // v7.7 ölçüm paylaşımı: kurulu, güncel paket + bu kategoride F9 ölçümü varsa. Tarayıcıda PPL-Catalog'un "fps"
    // formu açılır (yalnızca paket, ekran kartı, sürüm ve FPS); gönderen GitHub'da Submit'e basar, bot gerisini yapar.
    if (k && !update && !k->catalogPending) {
        for (std::size_t i = 0; i < g_m.mine.size(); ++i) {
            if (g_m.mine[i].packId != e.id) continue;
            const BenchResult& r = g_m.mineBench[i];
            if (r.mc != e.mc) break;
            const bool done = was_shared(g_m.mineFile[i]);
            ImGui::SetCursorScreenPos(ImVec2(q.x - 140, p.y + (kCardH - 8) * 0.5f + 21));
            ImGui::BeginDisabled(done);
            if (fx::button(done ? T("Paylaşıldı##fps") : T("FPS'ini paylaş##fps"), ImVec2(122, 24), false)) {
                const std::string code = catalog_fps_code(e.id, e.sha256, r.gpu, r.mc, r.avgFps, r.low1Fps, r.seconds);
                if (open_url(catalog_fps_issue_url(e.name, code))) {
                    g_m.shared += g_m.mineFile[i] + "\n";
                    write_text(data_file("fps-paylasilan.txt"), g_m.shared);
                } else a.add("Tarayıcı açılamadı. Ölçüm kodu panoya kopyalandı."), ImGui::SetClipboardText(code.c_str());
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered() && !done)
                ImGui::SetTooltip("%s", T("Başkaları bu paketi kurmadan önce kendi ekran kartında kaç FPS alacağını görsün. Paylaşılan: paket, ekran kartı adı, sürüm ve FPS."));
            break;
        }
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(base.x, base.y + kCardH));
}

} // namespace

void page_market(App& a) {
    page_header(T("Katalog Pazarı"),
                T("Topluluk paketleri. Katalog yalnızca hafif bir liste tutar, modlar doğrudan Modrinth'ten iner ve SHA-512 + SHA-256 ile doğrulanır."));
    if (a.watch.running() > 0) {
        // Oyun açıkken: ağ yok, kart yok (0 FPS).
        muted_wrapped(T("Oyun açıkken Katalog Pazarı duraklatılır. Oyunu kapatınca kaldığın yerden devam edersin."));
        return;
    }
    g_m.job.poll([](const std::string&) {});
    if (!g_m.loaded && g_m.fetchedAt < 0) {
        // İlk açılış: diskteki son kopya hemen gösterilir (yerel, en çok 512 KB), ağdaki liste arkadan gelir.
        std::string text, err;
        CatalogIndex idx;
        if (read_text(cache_file(a), text) && catalog_parse_index(text, idx, err)) g_m.idx = idx, g_m.loaded = true, g_m.fromCache = true;
    }
    if (!g_m.job.busy() && ImGui::GetTime() - g_m.fetchedAt > kRefreshSec) fetch_index(a);
    refresh_mine(a);
    pending_card(a);
    import_card(a);  // v7.4: .mrpack / CurseForge / Prism içe aktarma + başka launcher'dan taşıma
    filters(a);
    if (g_m.job.busy() && !g_m.loaded) ImGui::TextDisabled("%s", T("Katalog yükleniyor..."));
    if (!g_m.err.empty()) ImGui::TextColored(kWarn, "%s %s", T("Katalog alınamadı:"), g_m.err.c_str());
    if (g_m.fromCache)
        ImGui::TextDisabled("%s %s", g_m.job.busy() ? T("Güncelleniyor, son kopya gösteriliyor:") : T("Çevrimdışı, son kopya gösteriliyor:"),
                            [] {
                                std::string u = g_m.idx.updated.substr(0, 16);  // "2026-12-20T10:00" -> "2026-12-20 10:00"
                                if (u.size() > 10 && u[10] == 'T') u[10] = ' ';
                                return u;
                            }().c_str());

    CatalogFilter f;
    f.query = g_m.query, f.sort = g_m.sort;
    if (g_m.tag > 0) f.tag = kCatalogTags[g_m.tag - 1];
    const auto mcs = catalog_mc_list(g_m.idx);
    if (g_m.mc > 0 && g_m.mc <= static_cast<int>(mcs.size())) f.mc = mcs[g_m.mc - 1];
    const auto rows = catalog_filter(g_m.idx, f);
    if (g_m.loaded && rows.empty()) ImGui::TextDisabled("%s", T("Bu filtreye uyan paket yok."));
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::BeginChild("##katliste", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    const float w = ImGui::GetContentRegionAvail().x - 4;
    ImGuiListClipper clip;  // yalnızca görünen kartlar çizilir
    clip.Begin(static_cast<int>(rows.size()), kCardH);
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) pack_card(a, g_m.idx.packs[rows[static_cast<std::size_t>(i)]], w);
    ImGui::EndChild();
    confirm_popup(a);
}

} // namespace hl
