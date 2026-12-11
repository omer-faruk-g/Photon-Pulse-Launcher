// sockutil.h — v3.4 LAN paylaşımı için küçük soket yardımcıları (Windows Winsock2 / POSIX).
// Yalnızca launcher sürecinde, ayrı iş parçacıklarında kullanılır; oyun sürecine girmez.
// İçerik: UDP/TCP soketleri, yerel ağ adresi, varsayılan ağ geçidi, IPv4 sınıflandırma ve
// yerel ağdaki modem (UPnP) için düz HTTP/1.1 istemcisi (HTTPS istemcisi net.cpp'de; vekil sunucuya gitmesin diye ayrı).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace hl {

using sock_t = std::intptr_t;
constexpr sock_t kBadSock = -1;

bool   sock_init();  // Windows'ta WSAStartup (bir kez); POSIX'te her zaman true
void   sock_close(sock_t s);
bool   sock_recv_timeout(sock_t s, int ms);
sock_t udp_open();

// "a.b.c.d" <-> ağ sırasında olmayan (host order) 32 bit
bool        ipv4_parse(const std::string& s, std::uint32_t& out);
std::string ipv4_str(std::uint32_t ip);
// RFC 1918 özel ağ, 100.64.0.0/10 (CGNAT), 127/8, 169.254/16, 0/8: internetten doğrudan ulaşılamaz.
bool ipv4_not_public(std::uint32_t ip);
bool ipv4_is_cgnat(std::uint32_t ip);  // yalnızca 100.64.0.0/10

// Bu bilgisayarın 'dst' adresine çıkarken kullandığı yerel IPv4 (UDP connect + getsockname; paket gitmez).
bool local_ip_toward(const std::string& dst, std::string& out);
// Varsayılan ağ geçidi (Linux: /proc/net/route, Windows: GetBestRoute).
bool default_gateway(std::string& out);
// host:port'ta dinleyen bir TCP sunucusu var mı (zaman aşımlı connect).
bool tcp_probe(const std::string& host, int port, int timeoutMs);

// Düz HTTP/1.1 (yalnızca http://ip:port/yol; Connection: close). Yanıt gövdesi 'body'.
struct PlainHttp {
    int         status = 0;
    std::string body, err;
};
PlainHttp http_plain(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                     const std::string& body, int timeoutMs = 4000);
// "http://host:port/yol" -> parçalar. port yoksa 80.
bool split_http_url(const std::string& url, std::string& host, int& port, std::string& path);

} // namespace hl
