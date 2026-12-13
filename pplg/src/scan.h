// scan.h — pplg tarama akışı: hedefleri gezer, her dosyayı (ve arşiv girdilerini) YARA ile tarar, sonra işletim
// sistemi motorunu (Defender / ClamAV) çalıştırır. Sonuçlar satır satır JSON olarak emit() ile verilir.
// pplg hiçbir dosyayı taşımaz, değiştirmez ya da silmez: karantina ve silme launcher'da, kullanıcı tıklayınca olur.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "fsutil.h"
#include "yara_engine.h"

namespace pplg {

struct ScanOptions {
    std::vector<fs::path> targets;
    bool          osEngine = true;
    std::uint64_t maxFileBytes = 256ull << 20;  // daha büyük dosyalar YARA'da atlanır (rapor "atlandı" der)
    std::uint64_t maxFiles = 500000;
    int           suspiciousThreshold = 5;      // şüpheli puan toplamı eşiği
    int           ruleTimeoutSec = 20;          // dosya başına YARA zaman sınırı
};

// Bir dosyanın kararı: malware > suspicious > note (eşik altı şüpheli işaret) > clean.
struct Verdict {
    std::string level = "clean";
    int         score = 0;
    std::vector<std::pair<std::string, RuleHit>> hits;  // (iç yol, kural), kural başına bir kez
    std::string zip = "not-zip";                        // arşiv durumu (zipwalk.h)
};

// Bellekteki tek bir dosyayı değerlendirir (test için de kullanılır).
Verdict scan_buffer(const YaraEngine& y, const std::string& data, const ScanOptions& opt, std::string& err);

// v6.4: OS motorunun bildirdiği yol kabul edilir mi: mutlak, satır sonu içermez, sıradan dosya (sembolik bağ değil)
// ve tarama hedeflerinden birinin içinde.
bool os_hit_acceptable(const std::string& path, const std::vector<fs::path>& targets);

enum ExitCode { kClean = 0, kSuspicious = 1, kMalware = 2, kError = 3 };

int run_scan(const ScanOptions& opt, const YaraEngine& y, const std::function<void(const std::string&)>& emit,
             const std::function<bool()>& cancelled);

} // namespace pplg
