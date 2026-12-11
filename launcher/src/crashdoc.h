// crashdoc.h — v3.3 Akıllı Çökme Doktoru. Oyun sıfır dışı kodla kapanınca (gamewatch.h) bu çalışmaya ait
// crash-reports/crash-*.txt, logs/latest.log ve game_output.log'un yeni kısmı okunur; bilinen imzalardan biri aranır
// (eksik/yanlış bağımlılık, uyumsuz mod, yanlış Minecraft sürümü, çift mod, mixin hatası, bellek, Java, GPU sürücüsü).
// Ağ yok, tahmin yok: hiçbir imza eşleşmezse sonuç Unknown olur. Sorunlu mod kullanıcının mod klasöründeyse
// (<mcDir>/photonpulse/mods) tek tıkla <mod klasörü>/.disabled_by_ppl/ altına taşınabilir (geri alınabilir).
// Yalnızca launcher'da çalışır; oyun sürecine hiçbir şey eklemez.
#pragma once
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

enum class CrashKind {
    None,          // analiz yapılmadı
    Unknown,       // imza bulunamadı
    MissingDep,    // modId, depId gerekiyor ve yok
    WrongDep,      // modId, depId'nin başka sürümü gerekiyor (detail: bulunan sürüm)
    Incompatible,  // modId, depId ile uyumsuz
    WrongMc,       // modId bu Minecraft sürümünde çalışmaz (detail: oyundaki sürüm)
    Duplicate,     // modId birden çok kez yüklü
    MixinFail,     // modId'nin mixin'i uygulanamadı
    ModCrash,      // yığın izinde modId'nin mixin'i var (en olası şüpheli)
    OutOfMemory,   // Java bellek yetersiz (Xmx artırılmalı)
    HeapTooBig,    // Xmx bilgisayarın ayırabileceğinden büyük
    WrongJava,     // detail: sınıf dosyası sürümü
    GpuDriver,     // detail: sürücü dll'i ya da GL hatası
};

struct CrashDiag {
    CrashKind   kind = CrashKind::None;
    int         exitCode = 0;
    std::string modId, depId, detail;
    std::vector<std::string> suspects;  // yığın izindeki mod id'leri (sıklığa göre)
    std::string source;      // analiz edilen dosya (UTF-8 yol)
    std::string reportFile;  // crash-reports altındaki dosya adı ("" = yok)
    std::string jar;         // modId kullanıcının mod klasöründeyse jar adı (devre dışı bırakma düğmesi)
    std::string jarModId;    // jar'ın ait olduğu mod (modId ya da bir şüpheli)
    bool        show = false;  // pencere gösterilsin mi (imza bulundu ya da çökme raporu var)
};

// Saf metin analizi (test edilebilir). Bulunamazsa kind = Unknown.
CrashDiag crash_analyze_text(const std::string& text);

struct CrashSource {
    std::string text, path, reportFile;
};
// Bu çalışmaya ait kaynaklar, öncelik sırasıyla: çökme raporu, latest.log (son 2 MB), game_output.log (offset sonrası).
std::vector<CrashSource> crash_sources(const fs::path& gameDir, long long startAt, const fs::path& outLog,
                                       long long outOffset);
// Kaynakları sırayla dener; ilk tanınan imza kazanır. Kaynak yoksa kind = Unknown, show = false.
CrashDiag crash_analyze(const std::vector<CrashSource>& sources, int exitCode);

// startAt'ten (Unix saniyesi) sonra yazılmış en yeni crash-reports/crash-*.txt dosya adı; yoksa "".
std::string crash_latest_report(const fs::path& gameDir, long long startAt);

// modId (ya da sırayla şüpheliler) kullanıcının mod klasöründeki bir jar'a aitse d.jar / d.jarModId doldurulur.
void crash_resolve_jar(const fs::path& userDir, CrashDiag& d);

fs::path                 disabled_by_ppl_dir(const fs::path& userDir);  // <userDir>/.disabled_by_ppl
bool                     crash_disable_jar(const fs::path& userDir, const std::string& jar, std::string& err);
bool                     crash_restore_jar(const fs::path& userDir, const std::string& jar, std::string& err);
std::vector<std::string> crash_disabled_jars(const fs::path& userDir);

} // namespace hl
