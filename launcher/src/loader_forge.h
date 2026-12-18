// loader_forge.h — v7.4 Forge ve NeoForge kurulumu (HybridEngine'siz; büyük modpack'lerin kapısı).
//
// Yükleyicinin kendi resmi kurucusu (installer.jar) başsız çalıştırılır: java -jar <kurucu> --installClient <mcDir>.
// Kurucu Forge'un "processor" adımlarını (yamalı istemci, SRG eşlemeleri) kendisi yapar; PPL bunları yeniden yazmaz.
// Sürüm listeleri:
//   NeoForge  https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge  (1.20.2+)
//   Forge     https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json (1.12.2+, yeni kurucu)
// Kurucu maven'in .sha1 dosyasıyla doğrulanır, yalnızca kendi alan adından iner. Kurulan profilin üstüne PPL'in ince
// profili yazılır: versions/ppl-<forge|neoforge>-<mc>/ (inheritsFrom = kurucunun profili, kendi oyun klasörü).
#pragma once
#include <string>
#include <vector>

#include "job.h"
#include "platform.h"
#include "versions.h"

namespace hl {

// forge_possible / neoforge_possible: versions.h

// Saf seçiciler (testler): uyumlu en yeni kararlı sürüm; kararlı yoksa en yeni beta. Yoksa "".
std::string neoforge_pick(const std::string& versionsJson, const std::string& mc);
std::string neoforge_prefix(const std::string& mc);  // "1.21.1" -> "21.1.", "1.21" -> "21.0.", "26.1" -> "26.1.0."
std::string forge_pick(const std::string& promotionsJson, const std::string& mc);  // recommended, yoksa latest
std::string forge_installer_url(const std::string& loader, const std::string& mc, const std::string& ver);
// install_profile.json'dan kurulacak profil kimliği (yeni biçim "version", 1.12 biçimi install.target).
std::string forge_profile_id(const std::string& installProfileJson);

// Kurucuyu çalıştırır (vanilla sürüm ve Java önceden kurulmuş olmalı). ver boşsa önerilen sürüm seçilir.
// Başarıda versions/ppl-<loader>-<mc>/ ince profili hazırdır. Aynı sürüm zaten kuruluysa kurucu çalıştırılmaz.
bool forge_install(const fs::path& mcDir, const std::string& mc, const std::string& loader, const std::string& ver,
                   const std::string& javaComponent, Job& job, std::string& err);

} // namespace hl
