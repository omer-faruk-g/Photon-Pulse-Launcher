// app.cpp — sayfaların ortak yardımcıları (bkz. app.h).
#include "app.h"
#include "natives.h"
#include "engine_inst.h"

namespace hl {

int parse_int(const std::string& s, int def) {
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    return end == s.c_str() ? def : static_cast<int>(v);
}
float parse_float(const std::string& s, float def) {
    char* end = nullptr;
    const float v = std::strtof(s.c_str(), &end);
    return end == s.c_str() ? def : v;
}
std::string fmt2(float v) {
    char b[16];
    std::snprintf(b, sizeof(b), "%.2f", v);
    return b;
}

fs::path category_mods_dir(const Config& c) {
    if (c.modsDir.empty()) return user_mods_dir(P(c.mcDir));
    std::error_code ec;
    fs::create_directories(P(c.modsDir), ec);
    return P(c.modsDir);
}

// Legacy kategoride kurulum profili dışındaki sürüme HybridEngine + olay API'si kurar; hata oyunu durdurmaz.
static void engine_profile_install(const Config& c, const ModPlan& plan, const fs::path& profileMods, Job& j) {
    const EngineSync s = engine_sync(c, profileMods, true);
    if (!s.err.empty()) {
        j.log(s.err + ". " + plan.mc + " HybridEngine olmadan açılır.");
        return;
    }
    j.log(std::string(engine_full(plan.mc) ? "HybridEngine " : "HybridEngine Lite ") + plan.mc + " profilinde hazır");
    const std::string api = engine_event_api(plan.loader, plan.mc);
    if (api.empty()) return;
    const std::vector<std::string> have = profile_mod_ids(profileMods);
    auto has = [&](const char* id) { return std::find(have.begin(), have.end(), id) != have.end(); };
    if (has(api.c_str()) || (api == "fabric-api" && has("fabric"))) return;  // 1.16 öncesi Fabric API'nin kimliği "fabric"
    j.stage("Bağımlılık aranıyor: " + api);
    std::string e;
    if (!download_dep(api, plan, profileMods, j, e)) j.log(api + " indirilemedi (" + e + "): HUD kapalı olabilir");
}

bool prepare_mods(const Config& c, std::vector<std::string> candidates, bool apply, ModPrep& r, Job& j) {
    const fs::path userDir = category_mods_dir(c);
    // v7.4 Forge / NeoForge: Fabric taraması ve bağımlılık çözümü yok; sürüm sabit, jar'lar olduğu gibi eşitlenir
    // (HybridEngine jar'ı hariç: Fabric modudur). Kurulum resmi kurucuyla (loader_forge.cpp).
    if (!c.selMc.empty() && loader_is_forge(c.selLoader)) {
        r.plan = ModPlan{};
        r.plan.mc = c.selMc, r.plan.loader = c.selLoader;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(userDir, ec)) {
            const std::string n = U(e.path().filename());
            std::string l = n;
            for (auto& ch : l) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (!e.is_regular_file(ec) || l.size() < 5 || l.compare(l.size() - 4, 4, ".jar") != 0 || is_engine_jar_file(e.path())) continue;
            ModInfo m;
            m.file = n, m.name = n, m.loader = c.selLoader;
            r.plan.mods.push_back(m);
        }
        r.selMc = c.selMc, r.selLoader = c.selLoader;
        r.target = active_target(c);
        if (!apply) return true;
        j.stage("Sürüm kuruluyor: " + c.selMc + " (" + c.selLoader + ")");
        if (!version_install(P(c.mcDir), c.selMc, c.selLoader, j, r.err, P(r.target.gameDir), c.selLoaderVer)) return false;
        int n = 0;
        if (!natives_extract(P(c.mcDir), c.selMc, r.target.versionId, n, r.err)) return false;
        j.stage("Modlar eşitleniyor");
        return sync_mods(userDir, P(r.target.gameDir) / "mods", r.plan, r.err);
    }
    j.stage("Mod klasörü taranıyor");
    std::vector<ModInfo> mods = scan_mods(userDir);
    // v7.2: saf (vanilla) profilde mod yüklenmez; sürüm modlara göre değişmez, modlar profile kopyalanmaz.
    if (!c.selMc.empty() && c.selLoader == "vanilla") mods.clear();
    const bool hasMods = std::any_of(mods.begin(), mods.end(), [](const ModInfo& m) { return m.scanErr.empty(); });
    if (c.autoVersion && hasMods && candidates.empty()) {
        j.stage("Sürüm listesi alınıyor");
        std::vector<McVersion> vs;
        std::string e;
        if (versions_fetch(vs, e)) {
            for (const auto& v : vs)
                if (mc_is_release(v)) candidates.push_back(v.id);  // modlara göre seçimde yalnız kararlı sürümler
        } else {  // 7.4: süslü parantez yoktu, "else" iç if'e bağlanıyordu (her snapshot için yanlış günlük satırı)
            j.log("Sürüm listesi alınamadı, seçili sürüm kullanılıyor: " + e);
        }
    }
    candidates.push_back(kHomeMc);  // liste kurulum profilini içermez; yeniden eskiye sıralı yerine konur
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const std::string& x, const std::string& y) { return version_cmp(x, y) > 0; });
    r.plan = plan_mods(std::move(mods), candidates, c.selMc, c.selLoader, c.autoVersion && hasMods);
    Config t = c;
    t.selMc = r.plan.mc == kHomeMc ? "" : r.plan.mc;
    t.selLoader = r.plan.loader;
    r.selMc = t.selMc, r.selLoader = t.selLoader;
    r.target = active_target(t);
    const fs::path profileMods = P(r.target.gameDir) / "mods";
    if (!apply) {
        if (hasMods) r.plan.profileIds = profile_mod_ids(profileMods);
        evaluate_mods(r.plan);
        return true;
    }
    if (!r.target.home) {
        j.stage("Sürüm kuruluyor: " + r.plan.mc);
        if (!version_install(P(c.mcDir), r.plan.mc, r.plan.loader, j, r.err, P(r.target.gameDir))) return false;
        int n = 0;
        if (!natives_extract(P(c.mcDir), r.plan.mc, r.target.versionId, n, r.err)) return false;  // v7.2: 1.19 öncesi
        if (n > 0) j.log("Yerel kütüphaneler açıldı: " + std::to_string(n) + " dosya");
    }
    // v7.2: legacy (PvP) kategoride de kurulum profili dışındaki her sürüm HybridEngine (tam ya da Lite) alır. Jar ve
    // olay API'si (fabric-api / legacy-fabric-api) sürümün kendi profil mods klasörüne konur: kullanıcı mod klasörü ve
    // kurulum profilinin modpack kilidi değişmez.
    if (!r.target.home && c.catLegacy && engine_supports(r.plan.mc) && normalize_loader(r.plan.loader) != "vanilla")
        engine_profile_install(c, r.plan, profileMods, j);
    if (hasMods) {
        j.stage("Profil modları okunuyor");
        r.plan.profileIds = profile_mod_ids(profileMods);
        if (!resolve_deps(userDir, r.plan, j, r.err)) return false;
    }
    j.stage("Modlar eşitleniyor");
    return sync_mods(userDir, profileMods, r.plan, r.err);
}

// Dosyayı yeniden okuyup tek anahtarı yazar: mod (F6/F7, yeni anahtarlar) dosyayı değiştirmiş olabilir.
// Var olup okunamayan dosya kaydedilmez (load içeriği boşaltır; kaydetmek diğer ayarları silerdi).
void commit_prop(App& a, Props& p, const fs::path& path, const std::string& key, const std::string& val) {
    std::error_code ec;
    if (!p.load(path) && fs::exists(path, ec)) {
        a.add(U(path.filename()) + " okunamadı, kaydedilmedi");
        return;
    }
    p.set(key, val);
    a.add(p.save(path) ? "Kaydedildi: " + key + " = " + val + " (açık oyunda yeniden başlatınca geçerli)"
                       : U(path.filename()) + " yazılamadı");
}
} // namespace hl
