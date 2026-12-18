// page_store.cpp — v3.3 Modlar > Mağaza: Modrinth canlı arama, tek tıkla kurulum (SHA-512 + bağımlılıklar) ve
// güncelleyici. Mantık modstore.cpp'de; burada yalnızca arayüz ve Job'lar.
#include "app.h"

namespace hl {
using namespace hl::ui;
namespace {

struct Target {
    std::string mc, loader;
};
Target store_target(const App& a) {
    if (a.cfg.selMc.empty()) return {kHomeMc, "fabric"};
    return {a.cfg.selMc, a.cfg.selLoader};
}

std::vector<fs::path> store_dirs(const App& a) {
    return {a.user_dir(), P(active_target(a.cfg).gameDir) / "mods"};
}

std::string fmt_downloads(long long n) {
    char b[32];
    if (n >= 1000000) std::snprintf(b, sizeof(b), "%.1fM", static_cast<double>(n) / 1e6);
    else if (n >= 1000) std::snprintf(b, sizeof(b), "%.1fK", static_cast<double>(n) / 1e3);
    else std::snprintf(b, sizeof(b), "%lld", n);
    return b;
}

struct SearchOut {
    std::vector<StoreHit> hits;
    int total = 0;
    std::string err;
    bool instOk = false;
    StoreInstalled inst;
};

void start_search(App& a, int offset) {
    StoreUi& s = a.store;
    const Target t = store_target(a);
    const std::string q = s.query;
    s.lastSent = q + "|" + t.mc + "|" + t.loader + "|" + std::to_string(offset);
    s.offset = offset;
    auto out = std::make_shared<SearchOut>();
    s.job.start("Modrinth arama",
                [out, q, t, offset, dirs = store_dirs(a), needInst = !s.instLoaded](Job&) {
                    if (needInst) {
                        std::string ierr;
                        out->instOk = store_scan_installed({}, dirs, out->inst, ierr);
                    }
                    const HttpResult r = http_get(store_search_url(q, t.mc, t.loader, offset));
                    if (!r.ok()) return out->err = r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err, false;
                    return store_parse_search(r.body, out->hits, out->total, out->err);
                },
                [&a, out, offset](bool ok) {
                    StoreUi& st = a.store;
                    if (out->instOk) st.inst = out->inst, st.instLoaded = true;
                    st.err = ok ? "" : out->err;
                    if (!ok) return;
                    if (offset == 0) st.hits.clear();
                    st.hits.insert(st.hits.end(), out->hits.begin(), out->hits.end());
                    st.total = out->total;
                });
}

void install(App& a, const std::string& project, const std::string& title) {
    if (a.job.busy()) return;
    const Target t = store_target(a);
    auto inst = std::make_shared<StoreInstalled>(a.store.inst);
    auto res = std::make_shared<StoreInstallResult>();
    auto err = std::make_shared<std::string>();
    const bool needInst = !a.store.instLoaded;
    a.job.start(T("Modrinth'ten kuruluyor"),
                [=, user = a.user_dir(), dirs = store_dirs(a)](Job& j) {
                    if (needInst) {
                        j.stage("Kurulu modlar okunuyor");
                        if (!store_scan_installed({}, dirs, *inst, *err)) return false;
                    }
                    return store_install({}, user, *inst, project, t.mc, t.loader, &j, *res, *err);
                },
                [&a, inst, res, err, title](bool ok) {
                    a.store.inst = *inst;
                    a.store.instLoaded = true;
                    a.modsScanned = false;
                    a.store.updatesChecked = false;
                    for (const auto& s : res->skipped) a.add("Zaten kurulu, atlandı: " + s);
                    if (!ok) return a.add("Kurulamadı (" + title + "): " + *err);
                    a.add("Kuruldu: " + title + " (" + std::to_string(res->installed.size()) + " dosya, bağımlılıklar dahil)");
                });
}

void check_updates(App& a) {
    if (a.job.busy()) return;
    const Target t = store_target(a);
    auto inst = std::make_shared<StoreInstalled>();
    auto ups = std::make_shared<std::vector<StoreUpdate>>();
    auto err = std::make_shared<std::string>();
    a.job.start(T("Güncellemeler denetleniyor"),
                [=, dirs = store_dirs(a)](Job&) {
                    return store_scan_installed({}, dirs, *inst, *err) && store_check_updates({}, *inst, t.mc, t.loader, *ups, *err);
                },
                [&a, inst, ups, err](bool ok) {
                    if (!ok) return a.add("Güncelleme denetimi başarısız: " + *err);
                    a.store.inst = *inst;
                    a.store.instLoaded = true;
                    a.store.updates = *ups;
                    a.store.updatesChecked = true;
                    a.add(ups->empty() ? std::string("Tüm modlar güncel.")
                                       : std::to_string(ups->size()) + " mod için güncelleme var.");
                });
}

void apply_updates(App& a, std::vector<StoreUpdate> list) {
    if (a.job.busy() || list.empty()) return;
    auto done = std::make_shared<std::vector<std::string>>();
    auto err = std::make_shared<std::string>();
    a.job.start(T("Modlar güncelleniyor"),
                [=, user = a.user_dir()](Job& j) {
                    j.total = static_cast<int>(list.size());
                    for (const auto& u : list) {
                        if (j.cancel) return *err = "iptal edildi", false;
                        j.stage(u.oldFile + " -> " + u.ver.file.name);
                        std::string e;
                        if (!store_apply_update({}, user, u, e)) *err += (err->empty() ? "" : "; ") + u.oldFile + ": " + e;
                        else done->push_back(u.ver.file.name);
                        ++j.done;
                    }
                    return err->empty();
                },
                [&a, done, err](bool ok) {
                    for (const auto& f : *done) a.add("Güncellendi (SHA-512 doğrulandı, eskisi .ppl_old klasöründe): " + f);
                    if (!ok) a.add("Güncellenemeyen modlar: " + *err);
                    a.store.updates.clear();
                    a.store.updatesChecked = false;
                    a.store.instLoaded = false;
                    a.modsScanned = false;
                });
}

void updates_card(App& a) {
    StoreUi& s = a.store;
    card_begin("##guncel", T("Güncellemeler"), T("Mod klasöründeki jar'lar Modrinth'te SHA-512 ile tanınır. Eski sürüm silinmez, .ppl_old klasörüne taşınır."));
    ImGui::BeginDisabled(a.job.busy());
    if (ImGui::Button(T("Güncellemeleri denetle"), ImVec2(220, 0))) check_updates(a);
    if (!s.updates.empty()) {
        ImGui::SameLine();
        if (accent_button(T("Tümünü güncelle"), ImVec2(180, 0))) apply_updates(a, s.updates);
    }
    ImGui::EndDisabled();
    if (s.updatesChecked && s.updates.empty()) ImGui::TextColored(kOk, "%s", T("Tüm modlar güncel."));
    for (std::size_t i = 0; i < s.updates.size(); ++i) {
        const StoreUpdate& u = s.updates[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::TextUnformatted(u.oldFile.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("-> %s (%s)", u.ver.number.c_str(), u.ver.file.name.c_str());
        ImGui::SameLine();
        ImGui::BeginDisabled(a.job.busy());
        const bool go = ImGui::SmallButton(T("Güncelle"));
        ImGui::EndDisabled();
        ImGui::PopID();
        if (go) {
            apply_updates(a, {u});
            break;
        }
    }
    card_end();
}

} // namespace

void store_poll(App& a) {
    a.store.job.poll([](const std::string&) {});
}

void store_install_slug(App& a, const std::string& slug) { install(a, slug, slug); }

bool store_tabs(App& a);     // page_packs.cpp (v7.4)
void packs_section(App& a);  // page_packs.cpp (v7.4)

void store_section(App& a) {
    if (!store_tabs(a)) return packs_section(a);  // v7.4: kaynak paketi / shader / veri paketi / CurseForge
    StoreUi& s = a.store;
    const Target t = store_target(a);
    const std::string sub = Ts("Hedef: Minecraft ") + t.mc + " (" + t.loader + "). " +
                            T("Dosyalar SHA-512 ile doğrulanır, gerekli bağımlılıklar da kurulur.");
    card_begin("##magaza", T("Modrinth Mağaza"), sub.c_str());
    ImGui::SetNextItemWidth(kCtrlW + 120);
    if (ImGui::InputTextWithHint("##ara", T("Mod ara (ör. sodium, zoom, minimap)"), s.query, sizeof(s.query)))
        s.editAt = ImGui::GetTime();
    ImGui::SameLine();
    if (s.job.busy()) ImGui::TextDisabled("%s", T("Aranıyor..."));
    // Yazmayı 400 ms bekleyip arar; sürüm/yükleyici değişince ya da ilk açılışta (popüler modlar) yeniden arar.
    const std::string key = std::string(s.query) + "|" + t.mc + "|" + t.loader + "|";
    const bool stale = s.lastSent.compare(0, key.size(), key) != 0;
    if (!s.job.busy() && stale && (s.editAt < 0 || ImGui::GetTime() - s.editAt > 0.4)) {
        s.editAt = -1;
        start_search(a, 0);
    }
    if (!s.err.empty()) ImGui::TextColored(kWarn, "%s", s.err.c_str());
    if (s.hits.empty() && !s.job.busy() && s.err.empty()) ImGui::TextDisabled("%s", T("Sonuç yok."));
    for (std::size_t i = 0; i < s.hits.size(); ++i) {
        const StoreHit& h = s.hits[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::Separator();
        ImGui::PushFont(g_font.semi);
        ImGui::TextUnformatted(h.title.c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::TextDisabled("%s  |  %s %s", h.author.c_str(), fmt_downloads(h.downloads).c_str(), T("indirme"));
        const bool installed = s.inst.projects.count(h.id) != 0;
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 110);
        ImGui::BeginDisabled(installed || a.job.busy());
        const bool go = installed ? ImGui::Button(T("Kurulu"), ImVec2(100, 0)) : accent_button(T("Kur"), ImVec2(100, 0));
        ImGui::EndDisabled();
        muted_wrapped(h.desc.c_str());
        ImGui::PopID();
        if (go) install(a, h.id, h.title);
    }
    if (static_cast<int>(s.hits.size()) < s.total) {
        ImGui::BeginDisabled(s.job.busy());
        if (ImGui::Button(T("Daha fazla"), ImVec2(160, 0))) start_search(a, static_cast<int>(s.hits.size()));
        ImGui::EndDisabled();
    }
    card_end();
    ImGui::Dummy(ImVec2(0, 8));
    updates_card(a);
}

} // namespace hl
