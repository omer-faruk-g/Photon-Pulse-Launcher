// catalog_pack.h — v4.1 "Katalog için Paketle" sihirbazının mantığı (arayüz: ui_packwiz.cpp).
// Seçili kategorinin jar'ları SHA-512 ile Modrinth'te aranır (version_files yalnızca sha1/sha512 kabul eder);
// bulunan her jar için proje, sürüm, cdn.modrinth.com adresi, boyut ve SHA-1 alınır, SHA-256 yerelde hesaplanır.
// Modrinth'te bulunamayan, uyumsuz ya da Modrinth dışı adresli jar'lar güvenlik gereği pakete girmez.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "catalog.h"

namespace hl {

struct PackJar {
    std::string file, sha256, sha512;
    fs::path    path;
    bool        known = false;  // pakete girecek
    std::string reason;         // dışarıda kalma nedeni (known=false)
    CatalogMod  mod;
};

struct PackScan {
    std::vector<PackJar> jars;
    int                  included() const;
};

// Modrinth POST (testlerde sahte): yanıt gövdesi; başarısızsa false.
using CatalogPost = std::function<bool(const std::string& url, const std::string& body, std::string& resp)>;

// version_files yanıtından tek bir sha512'nin kaydı. mc/loader uyumu da denetlenir (reason doldurulur).
bool catalog_parse_known(const std::string& resp, const std::string& sha512, const std::string& mc, const std::string& loader,
                         CatalogMod& out, std::string& reason);

// dirs: kategorinin mod bırakma klasörü + oyun profilinin mods/ klasörü (aynı jar bir kez, SHA-512 ile).
bool catalog_pack_scan(const std::vector<fs::path>& dirs, const std::string& mc, const std::string& loader,
                       const CatalogPost& post, Job* job, PackScan& out, std::string& err);

std::string catalog_pack_id(const std::string& name);  // ad -> kimlik (bot sonuna yapımcıyı ekler)

// Kategori ayarları + taramada bulunan modlar -> manifest.
CatalogPack catalog_pack_build(const PackScan& s, const Category& k, const std::string& mc, const std::string& name,
                               const std::string& tag, const std::string& desc, const CatalogBench& bench);

// <mcDir>/photonpulse/exports/<kimlik>.pplpack.json
bool catalog_pack_write(const fs::path& mcDir, const CatalogPack& p, fs::path& out, std::string& err);

} // namespace hl
