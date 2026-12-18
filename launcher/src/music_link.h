// music_link.h — v7.3 launcher <-> oyun (HybridEngine modu) müzik köprüsü. Yalnızca 127.0.0.1 üzerinde UDP.
// Launcher rastgele bir portta dinler; port ve 16 baytlık oturum anahtarı OYNA'da hybridengine.properties'e
// (music.port, music.key) yazılır. Mod "PPLM1 <anahtar> HELLO" ve "PPLM1 <anahtar> CMD <komut>" gönderir; launcher
// son HELLO'nun geldiği adrese "PPLM1 NP ..." satırı yollar (şarkı değişince ve 2 sn'de bir; 6 sn gelmezse mod kutuyu
// gizler). Anahtarı bilmeyen yerel süreç komut gönderemez; paketler 512 baytla sınırlı.
#pragma once
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "sockutil.h"

namespace hl::music {

// Komutlar: toggle | next | prev | volup | voldown
bool link_parse(const std::string& pkt, const std::string& key, std::string& verb, std::string& arg);
// NP satırı: "PPLM1 NP <seri>\t<durum>\t<kaynak>\t<sanatçı>\t<şarkı>\t<ses 0-100>\t<oyun müziği: mute|duck|keep|off>"
// Alanlardaki sekme/satır sonu boşluğa çevrilir, her alan en çok 120 bayt (UTF-8 karakteri bölünmez).
std::string link_np(unsigned serial, const std::string& state, const std::string& source, const std::string& artist,
                    const std::string& title, int volume, const std::string& gameMusic);
std::string link_field(const std::string& s);

class GameLink {
public:
    ~GameLink() { close(); }
    bool open();  // 127.0.0.1:0; anahtar üretir
    void close();
    bool is_open() const { return sock_ != kBadSock; }
    int  port() const { return port_; }
    const std::string& key() const { return key_; }
    // Bekleyen paketleri okur (bloklamaz); geçerli komutları döndürür.
    std::vector<std::string> poll();
    void send(const std::string& line);  // son HELLO adresine (10 sn içinde HELLO yoksa gönderilmez)
    bool peer_alive() const;

private:
    sock_t sock_ = kBadSock;
    int port_ = 0;
    std::string key_;
    std::uint32_t peerIp_ = 0;
    std::uint16_t peerPort_ = 0;
    std::chrono::steady_clock::time_point lastHello_{};
};

} // namespace hl::music
