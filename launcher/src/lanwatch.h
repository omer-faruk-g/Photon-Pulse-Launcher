// lanwatch.h — v3.4 "Yerel Ağda Paylaş" (Open to LAN) algılama. Modsuz, 1.8'den en yeni sürüme kadar:
// Minecraft LAN dünyası her ~1,5 saniyede 224.0.2.60:4445 çoklu yayın grubuna "[MOTD]ad[/MOTD][AD]port[/AD]" gönderir.
// Launcher bu grubu ayrı bir iş parçacığında dinler (500 ms zaman aşımlı recv; oyun sürecine dokunmaz).
// Yalnızca bu bilgisayarda açık olan dünyalar "bizim" sayılır: duyurulan porta 127.0.0.1 üzerinden bağlanılabilmeli.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hl {

struct LanWorld {
    std::string  motd;      // dünya adı ("Oyuncu - Dünya")
    int          port = 0;  // yerel LAN portu
    std::string  from;      // duyuruyu gönderen IP
    bool         local = false;  // bu bilgisayarda (127.0.0.1:port açık)
    std::int64_t seenMs = 0;     // son duyuru (steady_clock ms)
};

// "[MOTD]...[/MOTD][AD]port[/AD]" paketini çözer. Port 1-65535 değilse ya da etiketler yoksa false.
// Eski sürümlerde AD "ip:port" biçiminde olabilir; son ':' sonrası port alınır.
bool lan_parse(const std::string& pkt, std::string& motd, int& port);

class LanWatcher {
public:
    ~LanWatcher() { stop(); }
    bool start(std::string& err);  // çoklu yayın grubuna katılır, iş parçacığını açar
    void stop();
    bool running() const { return run_.load(); }
    // Son 5 sn içinde duyurulan dünyalar (yeniden eskiye değil, port sırasıyla).
    std::vector<LanWorld> worlds() const;

private:
    void loop(std::intptr_t sock);
    std::atomic<bool>     run_{false};
    std::thread           th_;
    mutable std::mutex    m_;
    std::vector<LanWorld> list_;
};

} // namespace hl
