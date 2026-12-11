// modscan_test.cpp — mod tarayıcısı (v3.2 VirusTotal köprüsü): SHA-512 test vektörleri, Modrinth istek/yanıt
// biçimi, tarama (sahte Modrinth, ağ yok) ve bekletme / onay / devre dışı taşımaları.
// Derleme: launcher CMake hedefi modscan_test (tools/build_launcher.ps1 / build_launcher.sh çalıştırır).
#include <cstdio>
#include <string>

#include "modpack.h"
#include "modscan.h"
#include "sha512.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

static std::string sha512_of(const std::string& s) {
    Sha512 h;
    h.update(s.data(), s.size());
    return h.hex();
}

int main() {
    // FIPS 180-4 / NIST örnekleri
    check(sha512_of("") == "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e", "sha512 bos");
    check(sha512_of("abc") == "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f", "sha512 abc");
    check(sha512_of("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu") ==
              "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909",
          "sha512 iki blok");
    {
        Sha512 h;
        const std::string a(1000, 'a');
        for (int i = 0; i < 1000; ++i) h.update(a.data(), a.size());
        check(h.hex() == "e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973ebde0ff244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b", "sha512 milyon a");
    }

    check(modrinth_request_body({"aa", "bb"}) == "{\"hashes\":[\"aa\",\"bb\"],\"algorithm\":\"sha512\"}", "Modrinth istek govdesi");
    {
        std::set<std::string> known;
        std::string err;
        const bool ok = modrinth_parse_known("{\"AAAA\":{\"id\":\"x\"},\"cccc\":{\"id\":\"y\"}}", {"aaaa", "bbbb"}, known, err);
        check(ok && known.size() == 1 && known.count("aaaa"), "Modrinth yaniti: yalnizca sorulan ve bulunanlar");
        check(!modrinth_parse_known("[]", {"aaaa"}, known, err), "Modrinth yaniti: nesne degilse hata");
    }

    const std::string h64(64, 'a');
    check(virustotal_url(h64) == "https://www.virustotal.com/gui/file/" + h64, "VirusTotal adresi");
    check(virustotal_url("x/../../evil") == "" && virustotal_url(std::string(64, 'G')) == "", "gecersiz ozetle adres yok");

    // Tarama: geçici oyun klasörü, manifest yok -> mods/ altındaki tüm jar'lar taranır
    std::error_code ec;
    const fs::path game = fs::temp_directory_path(ec) / "modscan_test";
    fs::remove_all(game, ec);
    fs::create_directories(game / "mods", ec);
    write_text(game / "mods" / "modrinth.jar", "modrinth'te olan");
    write_text(game / "mods" / "dis.jar", "dis kaynakli");
    write_text(game / "mods" / "notlar.txt", "jar degil");
    std::string s256, s512, d256, d512;
    hash_file_256_512(game / "mods" / "modrinth.jar", s256, s512);
    hash_file_256_512(game / "mods" / "dis.jar", d256, d512);
    check(s512 == sha512_of("modrinth'te olan") && s256.size() == 64, "dosya ozetleri");

    int calls = 0;
    ModLookup fake = [&](const std::vector<std::string>& asked, std::set<std::string>& known, std::string&) {
        ++calls;
        for (const auto& h : asked)
            if (h == s512) known.insert(h);
        return true;
    };
    ModScanJob job{game, {}, {}, {}};
    ModScanResult r = mod_scan(job, fake);
    check(!r.lookupFailed && r.checked == 2, "iki jar tarandi (txt haric)");
    check(r.unverified.size() == 1 && r.unverified[0].name == "dis.jar" && r.unverified[0].sha256 == d256,
          "dogrulanmayan yalnizca dis.jar");

    // Önbellek: bilinenler yeniden sorulmaz; onaylı jar hiç taranmaz
    job.knownSha512 = r.knownSha512;
    job.hashCache = r.hashCache;
    job.approved = {d256};
    calls = 0;
    r = mod_scan(job, fake);
    check(calls == 0 && r.checked == 1 && r.unverified.empty(), "onayli + bilinen: ag cagrisi yok");

    // Ağ hatası: doğrulanmamış diye işaretlenmez
    ModLookup down = [](const std::vector<std::string>&, std::set<std::string>&, std::string& err) {
        err = "ag yok";
        return false;
    };
    r = mod_scan(ModScanJob{game, {}, {}, {}}, down);
    check(r.lookupFailed && r.unverified.empty() && r.err == "ag yok", "ag hatasi: soru yok");

    // Bekletme -> onay -> mods/ geri; bekletme -> devre dışı
    r = mod_scan(ModScanJob{game, {}, {}, {}}, fake);
    ModJar m = r.unverified.at(0);
    std::string err;
    check(mod_hold(game, m, err) && fs::exists(mod_hold_dir(game) / "dis.jar") && !fs::exists(game / "mods" / "dis.jar"),
          "Evet: jar .hybrid_hold altina tasindi");
    check(mod_scan(ModScanJob{game, {}, {}, {}}, fake).checked == 1, "bekletilen jar taranmaz (alt klasor)");
    std::vector<ModJar> held = mod_list_held(game);
    check(held.size() == 1 && held[0].sha256 == d256, "bekleyen liste yeniden okunur");
    check(mod_release(game, held[0], err) && fs::exists(game / "mods" / "dis.jar"), "Modu Onayla: mods/ altina geri");
    m = held[0];
    check(mod_hold(game, m, err) && mod_disable(game, m, err) && fs::exists(game / "mods" / ".hybrid_disabled" / "dis.jar"),
          "Devre Disi Birak: .hybrid_disabled altina");

    // Kilitli modpack onaylı jar'ı "fazla" saymaz
    write_text(game / "mods" / "dis.jar", "dis kaynakli");
    fs::create_directories(game / "hybridengine" / "modpack", ec);
    write_text(game / "hybridengine" / "modpack" / "manifest.json", "{\"files\": []}");
    check(modpack_verify(game).extra == 2, "kilit: onaysiz iki fazla jar");
    check(modpack_verify(game, {d256}).extra == 1, "kilit: onayli jar fazla sayilmaz");
    check(modpack_unlisted_jars(game).size() == 2, "kilit: manifest disi jar'lar taranir");

    fs::remove_all(game, ec);
    std::printf("%s (%d hata)\n", g_fail ? "modscan_test BASARISIZ" : "modscan_test tamam", g_fail);
    return g_fail ? 1 : 0;
}
