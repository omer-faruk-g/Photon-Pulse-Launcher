// os_engine.h — işletim sisteminin kendi antivirüs motoru: Windows'ta Microsoft Defender (MpCmdRun.exe),
// Linux ve macOS'ta yüklüyse ClamAV (clamscan). pplg bu araçları yalnızca okuma modunda çağırır: Defender'a
// -DisableRemediation verilir (kendi başına karantinaya almaz), clamscan'e silme/taşıma bayrağı verilmez.
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace pplg {

struct OsHit {
    std::string path, threat;
};

struct OsResult {
    std::string        engine;            // "defender" | "clamav" | ""
    bool               available = false;  // araç bulundu
    bool               ran = false;        // tarama tamamlandı
    std::string        note;               // kullanılamama nedeni ya da hata
    std::vector<OsHit> hits;
};

// Hedefleri sırayla taratır. cancelled() true dönerse alt süreç öldürülür.
OsResult os_scan(const std::vector<std::filesystem::path>& targets, const std::function<bool()>& cancelled);

// Çıktı ayrıştırıcıları (birim testi için ayrı).
std::vector<OsHit> parse_mpcmdrun(const std::string& out);
// MpCmdRun hata çıktısındaki kod ("0x80004005"), hata yoksa boş. MpCmdRun hem "tehdit bulundu" hem "tarama
// başarısız" için 2 ile çıkar; ayrım yalnızca çıktıdan yapılabilir (ör. Defender kapalı, başka antivirüs etkin).
std::string mpcmdrun_failure(const std::string& out);
std::vector<OsHit> parse_clamscan(const std::string& out);

// v7.0: clamscan'in tam yolu (PATH, sonra Homebrew/MacPorts klasörleri); yoksa "". isExec test için değiştirilebilir.
std::string find_clamscan(const std::string& pathEnv, const std::function<bool(const std::string&)>& isExec);
// v7.0 macOS: com.apple.quarantine değerinden indiren uygulamanın adı (bilgi satırı için; tehdit değildir).
std::string quarantine_origin(const std::string& xattrValue);

} // namespace pplg
