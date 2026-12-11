// lanshare.h — v3.4 Evrensel LAN paylaşımı (modsuz, launcher sürecinde).
// Akış: LanWatcher bu bilgisayarda açılan LAN dünyasını bulur -> kullanıcı "İnternette Paylaş" der ->
// portmap_open (UPnP / NAT-PMP) LAN portunu modemde dışarı açar -> davet adresi "dış IP:port".
// Minecraft LAN sunucusu tüm ağ arayüzlerini dinlediği için launcher trafiğe aracılık etmez (proxy yok, ek gecikme yok);
// yalnızca eşlemeyi yeniler ve dünya kapanınca (duyuru 10 sn kesilince) eşlemeyi siler.
// Manuel kip: modemde portu elle yönlendiren kullanıcı dış adresi kendisi yazar.
#pragma once
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "lanwatch.h"
#include "upnp.h"

namespace hl {

enum class ShareState { Idle, Opening, Shared, Failed };

struct ShareStatus {
    ShareState  state = ShareState::Idle;
    PortMap     map;
    LanWorld    world;
    MapFail     fail = MapFail::None;
    std::string err;
};

class LanShare {
public:
    explicit LanShare(LanWatcher& w) : watch_(w) {}
    ~LanShare() { stop(); }
    // world: LanWatcher'dan (local=true). manualAddress boş değilse UPnP denenmez, o adres kullanılır.
    void        share(const LanWorld& world, const std::string& manualAddress);
    void        stop();  // eşlemeyi siler (bloklar, en fazla ~4 sn)
    ShareStatus status() const;
    // Durum değiştikçe artar (arayüz yeni duyuru gerekip gerekmediğini anlar).
    unsigned    generation() const { return gen_.load(); }

private:
    void run(LanWorld world, std::string manual);
    void set(const ShareStatus& s);

    LanWatcher&             watch_;
    mutable std::mutex      m_;
    std::condition_variable cv_;
    std::thread             th_;
    std::atomic<bool>       stop_{false};
    std::atomic<unsigned>   gen_{0};
    ShareStatus             st_;
};

// "1.2.3.4:25565" ya da "alan.adi:25565" mı (komut satırına ve panoya güvenle gidebilir).
bool valid_join_address(const std::string& a);

} // namespace hl
