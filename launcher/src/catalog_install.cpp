// catalog_install.cpp — v4.1 Katalog Pazarı: talep üzerine kurulum (bkz. catalog.h).
// Yalnızca kullanıcı Kur'a basınca, Job içinde çalışır. Jar'lar doğrudan cdn.modrinth.com'dan iner; boyut, SHA-1
// (indirirken), SHA-512 ve SHA-256 tutmayan dosya silinir. Oyun açıkken Kur düğmesi kapalıdır (0 FPS).
#include "catalog.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>
#include <set>
#include <thread>

#include "launch.h"
#include "net.h"
#include "secure.h"
#include "sha512.h"

namespace hl {
namespace {

constexpr int kParallel = 4;  // Modrinth CDN'e aynı anda en çok 4 bağlantı

// v6.2: ilk adres ve tüm yönlendirmeler *.modrinth.com içinde kalmalı (https), gövde manifestteki boyutu aşamaz.
bool do_download(const CatalogNet& n, const CatalogMod& m, const fs::path& dst, std::string& err, const std::atomic<bool>* cancel) {
    if (n.download) return n.download(m.url, dst, m.sha1, err);
    NetPolicy pol;
    pol.pinHost = kCatalogCdnHost;
    pol.maxBytes = static_cast<std::size_t>(m.size);
    return http_download(m.url, dst, m.sha1, err, cancel, &pol);
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Tek jar: hedefte aynı dosya varsa indirmez; yoksa .ppl_dl'e indirir, dört denetimden sonra taşır.
bool fetch_one(const CatalogNet& net, const CatalogMod& m, const fs::path& modsDir, Job* job, bool& reused, std::string& err) {
    std::string e;
    if (!catalog_safe_url(m, e)) return err = e, false;  // manifest zaten denetlendi; yine de son kapı
    if (!catalog_valid_file(m.file)) return err = "geçersiz dosya adı: " + m.file, false;  // son kapı (Zip Slip / yol aşımı)
    const fs::path dst = modsDir / P(m.file);
    std::error_code ec;
    if (!path_within(modsDir, dst) || fs::is_symlink(dst, ec)) return err = m.file + ": hedef mod klasörünün dışında", false;
    std::string s256, s512;
    reused = false;
    if (fs::is_regular_file(dst, ec) && static_cast<long long>(fs::file_size(dst, ec)) == m.size &&
        hash_file_256_512(dst, s256, s512) && s256 == m.sha256 && s512 == m.sha512)
        return reused = true, true;
    const fs::path tmp = modsDir / ".ppl_dl" / P(m.file);
    if (!do_download(net, m, tmp, e, job ? &job->cancel : nullptr)) return err = m.file + ": " + e, false;
    const long long got = static_cast<long long>(fs::file_size(tmp, ec));
    if (ec || got != m.size) {
        fs::remove(tmp, ec);
        return err = m.file + ": boyut uyuşmuyor", false;
    }
    if (!hash_file_256_512(tmp, s256, s512) || s512 != m.sha512 || s256 != m.sha256) {
        fs::remove(tmp, ec);
        return err = m.file + ": SHA-512/SHA-256 uyuşmuyor, dosya silindi", false;
    }
    if (fs::exists(dst, ec)) fs::remove(dst, ec);
    fs::rename(tmp, dst, ec);
    if (ec) return err = m.file + ": taşınamadı (" + ec.message() + ")", false;
    return true;
}

} // namespace

bool catalog_download_mods(const CatalogNet& net, const CatalogPack& p, const fs::path& modsDir, Job* job, CatalogInstallOut& out,
                           std::string& err) {
    std::error_code ec;
    fs::create_directories(modsDir / ".ppl_dl", ec);
    if (ec) return err = "mod klasörü oluşturulamadı: " + U(modsDir), false;
    if (job) job->total = static_cast<int>(p.mods.size()), job->done = 0;
    std::atomic<std::size_t> next{0};
    std::atomic<int>         downloaded{0}, reused{0};
    std::atomic<bool>        failed{false};
    std::mutex               m;
    std::string              firstErr;
    auto worker = [&] {
        for (;;) {
            if (failed || (job && job->cancel)) return;
            const std::size_t i = next++;
            if (i >= p.mods.size()) return;
            const CatalogMod& mod = p.mods[i];
            if (job) job->stage(mod.file);
            bool was = false;
            std::string e;
            if (!fetch_one(net, mod, modsDir, job, was, e)) {
                std::lock_guard<std::mutex> l(m);
                if (firstErr.empty()) firstErr = e;
                failed = true;
                return;
            }
            ++(was ? reused : downloaded);
            if (job) ++job->done;
        }
    };
    const int n = std::min<int>(kParallel, static_cast<int>(p.mods.size()));
    std::vector<std::thread> pool;
    for (int i = 1; i < n; ++i) pool.emplace_back(worker);
    worker();
    for (auto& t : pool) t.join();
    fs::remove_all(modsDir / ".ppl_dl", ec);
    out.downloaded = downloaded, out.reused = reused;
    if (failed) return err = firstErr, false;
    if (job && job->cancel) return err = "iptal edildi", false;
    for (const auto& mod : p.mods) out.sha256s.push_back(mod.sha256);
    return true;
}

int catalog_retire_old(const CatalogPack& oldPack, const CatalogPack& newPack, const fs::path& modsDir) {
    std::set<std::string> keep;
    for (const auto& m : newPack.mods) keep.insert(lower(m.file));
    int moved = 0;
    std::error_code ec;
    for (const auto& m : oldPack.mods) {
        if (keep.count(lower(m.file)) || !catalog_valid_file(m.file)) continue;
        const fs::path src = modsDir / P(m.file);
        std::string s256, s512;
        // Yalnızca pakette kurulan dosyanın kendisi taşınır: kullanıcı aynı adla başka bir jar koyduysa dokunulmaz.
        if (!fs::is_regular_file(src, ec) || !hash_file_256_512(src, s256, s512) || s256 != m.sha256) continue;
        fs::create_directories(modsDir / ".ppl_old", ec);
        fs::rename(src, modsDir / ".ppl_old" / P(m.file), ec);
        if (!ec) ++moved;
    }
    return moved;
}

fs::path catalog_saved_manifest(const Config& c, const std::string& categoryId) {
    return category_root(c, categoryId) / "catalog.pplpack.json";
}

std::string catalog_make_category(Config& c, const CatalogPack& p, const std::string& manifestSha256) {
    std::string name = p.name.substr(0, 20);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    if (!valid_category_name(name)) name = "Katalog";
    std::string pick = name;
    for (int n = 2; n < 100; ++n) {
        bool used = false;
        for (const auto& k : c.categories) used |= k.name == pick;
        if (!used) break;
        pick = name + " (" + std::to_string(n) + ")";
    }
    const std::string id = category_add(c, pick);
    Category* k = id.empty() ? nullptr : category_find(c, id);
    if (!k) return "";
    k->selMc = p.mc, k->selLoader = p.loader, k->autoVersion = false;  // paket sürümüne sabitlenir
    k->xmxMb = p.xmxMb;
    k->hudFps = p.hudFps, k->hudCps = p.hudCps, k->hudPing = p.hudPing, k->hudZoom = p.hudZoom;
    k->zoomKey = p.zoomKey, k->zoomFactor = p.zoomFactor, k->quick = p.quick, k->analysis = false;
    k->catalogId = p.id, k->catalogSha256 = manifestSha256, k->catalogPending = true;
    return id;
}

} // namespace hl
