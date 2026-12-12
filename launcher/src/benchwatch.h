// benchwatch.h — v4.0: oyun açıkken <oyun>/hybridengine/bench klasörünü işletim sistemi bildirimiyle bekler
// (Windows FindFirstChangeNotification, Linux inotify). Bekleyen thread hiç CPU kullanmaz ve oyuna dokunmaz.
// Yeni benchmark dosyası gelince kartı hemen çizer (benchcard.h); sonuçlar poll() ile arayüze verilir.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

struct BenchEvent {
    fs::path    card;  // üretilen PNG (boşsa hata)
    std::string err;
    std::string summary;  // "412 FPS ortalama, en çok: Sodium 0.84 ms"
};

// Klasördeki kartı olmayan bench dosyalarının kartlarını çizer (zaten çizilmişse atlar).
std::vector<BenchEvent> bench_process(const fs::path& gameDir, const std::string& accent);

class BenchWatch {
public:
    BenchWatch();
    ~BenchWatch();
    void start(const fs::path& gameDir, const std::string& accent, void (*wake)());  // önceki izlemeyi durdurur
    void stop();
    std::vector<BenchEvent> poll();
    bool active() const;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace hl
