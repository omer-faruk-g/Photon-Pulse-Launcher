// music_link.cpp — bkz. music_link.h
#include "music_link.h"

#include <cstring>

#include "vault.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace hl::music {

std::string link_field(const std::string& s) {
    std::size_t k = s.size();
    if (k > 120) {  // UTF-8 karakterini bölmeden kes
        k = 120;
        while (k > 0 && (static_cast<unsigned char>(s[k]) & 0xC0) == 0x80) --k;
    }
    std::string r = s.substr(0, k);
    for (char& c : r) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) c = ' ';
    }
    return r;
}

std::string link_np(unsigned serial, const std::string& state, const std::string& source, const std::string& artist,
                    const std::string& title, int volume, const std::string& gameMusic) {
    return "PPLM1 NP " + std::to_string(serial) + "\t" + link_field(state) + "\t" + link_field(source) + "\t" + link_field(artist) +
           "\t" + link_field(title) + "\t" + std::to_string(volume < 0 ? 0 : volume > 100 ? 100 : volume) + "\t" + link_field(gameMusic);
}

bool link_parse(const std::string& pkt, const std::string& key, std::string& verb, std::string& arg) {
    if (key.empty() || pkt.size() > 512) return false;
    const std::string head = "PPLM1 " + key + " ";
    if (pkt.compare(0, head.size(), head) != 0) return false;
    const std::string rest = pkt.substr(head.size());
    const std::size_t sp = rest.find(' ');
    verb = rest.substr(0, sp);
    arg = sp == std::string::npos ? "" : rest.substr(sp + 1);
    while (!arg.empty() && (arg.back() == '\n' || arg.back() == '\r')) arg.pop_back();
    if (verb == "HELLO") return true;
    if (verb != "CMD") return false;
    return arg == "toggle" || arg == "next" || arg == "prev" || arg == "volup" || arg == "voldown";
}

#ifdef _WIN32
using native_t = SOCKET;
#else
using native_t = int;
#endif

bool GameLink::open() {
    if (sock_ != kBadSock) return true;
    sock_t s = udp_open();
    if (s == kBadSock) return false;
    const native_t n = static_cast<native_t>(s);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = 0;
    socklen_t len = sizeof(a);
    if (::bind(n, reinterpret_cast<const sockaddr*>(&a), sizeof(a)) != 0 ||
        getsockname(n, reinterpret_cast<sockaddr*>(&a), &len) != 0) {
        sock_close(s);
        return false;
    }
#ifdef _WIN32
    u_long nb = 1;
    ioctlsocket(n, FIONBIO, &nb);
#else
    fcntl(n, F_SETFL, fcntl(n, F_GETFL, 0) | O_NONBLOCK);
#endif
    std::uint8_t rnd[16];
    if (!random_bytes(rnd, sizeof(rnd))) {
        sock_close(s);
        return false;
    }
    static const char* hx = "0123456789abcdef";
    key_.clear();
    for (std::uint8_t b : rnd) key_ += hx[b >> 4], key_ += hx[b & 15];
    sock_ = s;
    port_ = ntohs(a.sin_port);
    return true;
}

void GameLink::close() {
    if (sock_ != kBadSock) sock_close(sock_);
    sock_ = kBadSock, port_ = 0, peerIp_ = 0, peerPort_ = 0;
}

std::vector<std::string> GameLink::poll() {
    std::vector<std::string> cmds;
    if (sock_ == kBadSock) return cmds;
    char buf[600];
    for (int i = 0; i < 64; ++i) {
        sockaddr_in from{};
        socklen_t fl = sizeof(from);
        const int n = static_cast<int>(::recvfrom(static_cast<native_t>(sock_), buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &fl));
        if (n <= 0) break;
        if (ntohl(from.sin_addr.s_addr) != INADDR_LOOPBACK) continue;  // yalnızca bu bilgisayar
        std::string verb, arg;
        if (!link_parse(std::string(buf, static_cast<std::size_t>(n)), key_, verb, arg)) continue;
        peerIp_ = ntohl(from.sin_addr.s_addr), peerPort_ = ntohs(from.sin_port);
        lastHello_ = std::chrono::steady_clock::now();
        if (verb == "CMD") cmds.push_back(arg);
        else cmds.push_back("hello");
    }
    return cmds;
}

bool GameLink::peer_alive() const {
    return peerPort_ != 0 && std::chrono::steady_clock::now() - lastHello_ < std::chrono::seconds(10);
}

void GameLink::send(const std::string& line) {
    if (sock_ == kBadSock || !peer_alive()) return;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = htonl(peerIp_);
    to.sin_port = htons(peerPort_);
    ::sendto(static_cast<native_t>(sock_), line.data(), static_cast<int>(line.size()), 0, reinterpret_cast<const sockaddr*>(&to),
             sizeof(to));
}

} // namespace hl::music
