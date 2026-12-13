// lanwatch.cpp — bkz. lanwatch.h
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX  // windows.h min/max makroları std::min/max ile çakışmasın
#endif
#endif
#include "lanwatch.h"

#include <algorithm>
#include <chrono>
#include <cstring>

#include "sockutil.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace hl {

namespace {

constexpr const char* kGroup = "224.0.2.60";
constexpr int         kPort = 4445;
constexpr std::int64_t kStaleMs = 5000;

std::int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string between(const std::string& s, const char* open, const char* close) {
    const std::size_t a = s.find(open);
    if (a == std::string::npos) return {};
    const std::size_t b = s.find(close, a + std::strlen(open));
    if (b == std::string::npos) return {};
    return s.substr(a + std::strlen(open), b - a - std::strlen(open));
}

} // namespace

bool lan_parse(const std::string& pkt, std::string& motd, int& port) {
    if (pkt.find("[MOTD]") == std::string::npos || pkt.find("[/MOTD]") == std::string::npos) return false;
    std::string ad = between(pkt, "[AD]", "[/AD]");
    if (ad.empty()) return false;
    const std::size_t colon = ad.rfind(':');
    if (colon != std::string::npos) ad = ad.substr(colon + 1);
    if (ad.empty() || ad.size() > 5 || ad.find_first_not_of("0123456789") != std::string::npos) return false;
    const int p = std::stoi(ad);
    if (p < 1 || p > 65535) return false;
    motd = between(pkt, "[MOTD]", "[/MOTD]");
    if (motd.size() > 128) motd.resize(128);
    port = p;
    return true;
}

bool LanWatcher::start(std::string& err) {
    if (run_) return true;
    const sock_t s = udp_open();
    if (s == kBadSock) return err = "UDP soketi açılamadı", false;
    const auto fd = static_cast<decltype(::socket(0, 0, 0))>(s);
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
#ifdef SO_REUSEPORT
    setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, reinterpret_cast<const char*>(&yes), sizeof(yes));
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(kPort);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
        sock_close(s);
        return err = "4445 numaralı UDP portu dinlenemedi (başka bir launcher dinliyor olabilir)", false;
    }
    ip_mreq mr{};
    inet_pton(AF_INET, kGroup, &mr.imr_multiaddr);
    mr.imr_interface.s_addr = htonl(INADDR_ANY);
    if (setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char*>(&mr), sizeof(mr)) != 0) {
        sock_close(s);
        return err = "LAN çoklu yayın grubuna katılınamadı", false;
    }
    sock_recv_timeout(s, 500);
    run_ = true;
    th_ = std::thread([this, s] { loop(s); });
    return true;
}

void LanWatcher::stop() {
    run_ = false;
    if (th_.joinable()) th_.join();
    std::lock_guard<std::mutex> l(m_);
    list_.clear();
}

void LanWatcher::loop(std::intptr_t s) {
    const auto fd = static_cast<decltype(::socket(0, 0, 0))>(s);
    char buf[1500];
    while (run_) {
        sockaddr_in from{};
        socklen_t len = sizeof(from);
        const auto n = ::recvfrom(fd, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &len);
        const std::int64_t t = now_ms();
        if (n > 0) {
            std::string motd;
            int port = 0;
            if (lan_parse(std::string(buf, static_cast<std::size_t>(n)), motd, port)) {
                const std::string ip = ipv4_str(ntohl(from.sin_addr.s_addr));
                bool known = false, wasLocal = false;
                {
                    std::lock_guard<std::mutex> l(m_);
                    for (auto& w : list_)
                        if (w.port == port && w.from == ip) known = true, wasLocal = w.local;
                }
                // Yerellik denetimi yalnızca yeni duyuruda (kısa TCP bağlantısı; oyuna yük bindirmez).
                const bool local = known ? wasLocal : tcp_probe("127.0.0.1", port, 300);
                std::lock_guard<std::mutex> l(m_);
                auto it = std::find_if(list_.begin(), list_.end(), [&](const LanWorld& w) { return w.port == port && w.from == ip; });
                if (it == list_.end()) {
                    if (list_.size() < 32) list_.push_back({motd, port, ip, local, t});  // v6.2: sahte duyuru seli sınırı
                }
                else it->motd = motd, it->seenMs = t;
            }
        }
        std::lock_guard<std::mutex> l(m_);
        list_.erase(std::remove_if(list_.begin(), list_.end(), [t](const LanWorld& w) { return t - w.seenMs > kStaleMs; }),
                    list_.end());
    }
    sock_close(s);
}

std::vector<LanWorld> LanWatcher::worlds() const {
    std::lock_guard<std::mutex> l(m_);
    std::vector<LanWorld> v = list_;
    std::sort(v.begin(), v.end(), [](const LanWorld& a, const LanWorld& b) { return a.port < b.port; });
    return v;
}

} // namespace hl
