// sockutil.cpp — bkz. sockutil.h
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX  // windows.h min/max makroları std::min/max ile çakışmasın
#endif
#endif
#include "sockutil.h"

#include "secure.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <cerrno>
#endif

#ifdef __APPLE__
#include <sys/types.h>
#include <sys/socket.h>
#include <net/if.h>
#include <net/route.h>
#include <netinet/in.h>
#include <sys/sysctl.h>
#include <vector>
#endif

namespace hl {

namespace {

sockaddr_in make_addr(std::uint32_t ip, int port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<std::uint16_t>(port));
    a.sin_addr.s_addr = htonl(ip);
    return a;
}

bool set_nonblock(sock_t s, bool on) {
#ifdef _WIN32
    u_long v = on ? 1 : 0;
    return ioctlsocket(static_cast<SOCKET>(s), FIONBIO, &v) == 0;
#else
    const int f = fcntl(static_cast<int>(s), F_GETFL, 0);
    return f >= 0 && fcntl(static_cast<int>(s), F_SETFL, on ? (f | O_NONBLOCK) : (f & ~O_NONBLOCK)) == 0;
#endif
}

// Zaman aşımlı bağlanma; başarılıysa soket engelleyen kipe geri alınır.
sock_t tcp_connect(std::uint32_t ip, int port, int timeoutMs) {
    sock_t s = static_cast<sock_t>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (s == kBadSock || static_cast<long long>(s) < 0) return kBadSock;
    set_nonblock(s, true);
    const sockaddr_in a = make_addr(ip, port);
    const int r = ::connect(static_cast<decltype(::socket(0, 0, 0))>(s), reinterpret_cast<const sockaddr*>(&a), sizeof(a));
    bool ok = r == 0;
    if (!ok) {
#ifdef _WIN32
        const bool pending = WSAGetLastError() == WSAEWOULDBLOCK;
        WSAPOLLFD p{static_cast<SOCKET>(s), POLLWRNORM, 0};
        if (pending && WSAPoll(&p, 1, timeoutMs) == 1 && !(p.revents & (POLLERR | POLLHUP))) ok = true;
#else
        const bool pending = errno == EINPROGRESS;
        pollfd p{static_cast<int>(s), POLLOUT, 0};
        if (pending && ::poll(&p, 1, timeoutMs) == 1 && !(p.revents & (POLLERR | POLLHUP))) ok = true;
#endif
        if (ok) {
            int e = 0;
            socklen_t len = sizeof(e);
            ok = getsockopt(static_cast<decltype(::socket(0, 0, 0))>(s), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&e), &len) == 0 && e == 0;
        }
    }
    if (!ok) {
        sock_close(s);
        return kBadSock;
    }
    set_nonblock(s, false);
    return s;
}

} // namespace

bool sock_init() {
#ifdef _WIN32
    static const bool ok = [] {
        WSADATA d;
        return WSAStartup(MAKEWORD(2, 2), &d) == 0;
    }();
    return ok;
#else
    return true;
#endif
}

void sock_close(sock_t s) {
    if (s == kBadSock) return;
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(s));
#else
    ::close(static_cast<int>(s));
#endif
}

bool sock_recv_timeout(sock_t s, int ms) {
#ifdef _WIN32
    DWORD v = static_cast<DWORD>(ms);
    return setsockopt(static_cast<SOCKET>(s), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&v), sizeof(v)) == 0;
#else
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    return setsockopt(static_cast<int>(s), SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0;
#endif
}

sock_t udp_open() {
    if (!sock_init()) return kBadSock;
    const auto s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
    return s == INVALID_SOCKET ? kBadSock : static_cast<sock_t>(s);
#else
    return s < 0 ? kBadSock : static_cast<sock_t>(s);
#endif
}

bool ipv4_parse(const std::string& s, std::uint32_t& out) {
    unsigned a, b, c, d;
    char tail;
    if (std::sscanf(s.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4) return false;
    if (a > 255 || b > 255 || c > 255 || d > 255) return false;
    out = (a << 24) | (b << 16) | (c << 8) | d;
    return true;
}

std::string ipv4_str(std::uint32_t ip) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
    return buf;
}

bool ipv4_is_cgnat(std::uint32_t ip) { return (ip & 0xFFC00000u) == 0x64400000u; }

bool ipv4_not_public(std::uint32_t ip) {
    const std::uint32_t a = ip >> 24;
    return a == 0 || a == 10 || a == 127 || (ip & 0xFFF00000u) == 0xAC100000u || (ip & 0xFFFF0000u) == 0xC0A80000u ||
           (ip & 0xFFFF0000u) == 0xA9FE0000u || ipv4_is_cgnat(ip) || a >= 224;
}

bool local_ip_toward(const std::string& dst, std::string& out) {
    std::uint32_t ip;
    if (!ipv4_parse(dst, ip)) return false;
    sock_t s = udp_open();
    if (s == kBadSock) return false;
    const sockaddr_in a = make_addr(ip, 9);
    bool ok = ::connect(static_cast<decltype(::socket(0, 0, 0))>(s), reinterpret_cast<const sockaddr*>(&a), sizeof(a)) == 0;
    if (ok) {
        sockaddr_in me{};
        socklen_t len = sizeof(me);
        ok = getsockname(static_cast<decltype(::socket(0, 0, 0))>(s), reinterpret_cast<sockaddr*>(&me), &len) == 0;
        if (ok) out = ipv4_str(ntohl(me.sin_addr.s_addr));
    }
    sock_close(s);
    return ok && out != "0.0.0.0";
}

bool default_gateway(std::string& out) {
#ifdef _WIN32
    MIB_IPFORWARDROW row{};
    if (GetBestRoute(0, 0, &row) != NO_ERROR || row.dwForwardNextHop == 0) return false;
    out = ipv4_str(ntohl(row.dwForwardNextHop));
    return true;
#elif defined(__APPLE__)
    // v7.0 macOS: yönlendirme tablosu sysctl(NET_RT_FLAGS, RTF_GATEWAY) ile; hedefi 0.0.0.0 olan ilk IPv4 ağ geçidi.
    int mib[6] = {CTL_NET, PF_ROUTE, 0, AF_INET, NET_RT_FLAGS, RTF_GATEWAY};
    std::size_t len = 0;
    if (sysctl(mib, 6, nullptr, &len, nullptr, 0) != 0 || len == 0) return false;
    std::vector<char> buf(len);
    if (sysctl(mib, 6, buf.data(), &len, nullptr, 0) != 0) return false;
    auto rnd = [](std::size_t n) { return n ? (1 + ((n - 1) | (sizeof(std::uint32_t) - 1))) : sizeof(std::uint32_t); };
    for (std::size_t off = 0; off + sizeof(rt_msghdr) <= len;) {
        const auto* rt = reinterpret_cast<const rt_msghdr*>(buf.data() + off);
        if (rt->rtm_msglen == 0) break;
        const char* sp = reinterpret_cast<const char*>(rt + 1);
        const sockaddr* sa[RTAX_MAX] = {};
        for (int i = 0; i < RTAX_MAX; ++i)
            if (rt->rtm_addrs & (1 << i)) {
                sa[i] = reinterpret_cast<const sockaddr*>(sp);
                sp += rnd(sa[i]->sa_len);
            }
        const auto* dst = reinterpret_cast<const sockaddr_in*>(sa[RTAX_DST]);
        const auto* gw = reinterpret_cast<const sockaddr_in*>(sa[RTAX_GATEWAY]);
        if (dst && gw && dst->sin_family == AF_INET && gw->sin_family == AF_INET && dst->sin_addr.s_addr == 0 &&
            gw->sin_addr.s_addr != 0) {
            out = ipv4_str(ntohl(gw->sin_addr.s_addr));
            return true;
        }
        off += rt->rtm_msglen;
    }
    return false;
#else
    std::ifstream f("/proc/net/route");
    std::string line;
    std::getline(f, line);  // başlık
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        std::string iface, dest, gw;
        if (!(ss >> iface >> dest >> gw) || dest != "00000000") continue;
        const std::uint32_t le = static_cast<std::uint32_t>(std::stoul(gw, nullptr, 16));
        if (!le) continue;
        out = ipv4_str(ntohl(le));  // dosyada ağ sırası, onaltılık
        return true;
    }
    return false;
#endif
}

bool tcp_probe(const std::string& host, int port, int timeoutMs) {
    std::uint32_t ip;
    if (!sock_init() || !ipv4_parse(host, ip)) return false;
    const sock_t s = tcp_connect(ip, port, timeoutMs);
    if (s == kBadSock) return false;
    sock_close(s);
    return true;
}

bool split_http_url(const std::string& url, std::string& host, int& port, std::string& path) {
    if (url.rfind("http://", 0) != 0) return false;
    const std::string rest = url.substr(7);
    const std::size_t slash = rest.find('/');
    const std::string hp = rest.substr(0, slash);
    path = slash == std::string::npos ? "/" : rest.substr(slash);
    const std::size_t colon = hp.find(':');
    host = hp.substr(0, colon);
    port = 80;
    if (colon != std::string::npos) {
        try {
            port = std::stoi(hp.substr(colon + 1));
        } catch (...) {
            return false;
        }
    }
    return !host.empty() && port > 0 && port < 65536;
}

PlainHttp http_plain(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                     const std::string& body, int timeoutMs) {
    PlainHttp r;
    std::string host, path;
    int port = 80;
    std::uint32_t ip;
    // v6.2: yalnızca yerel ağ (localhost/özel IPv4); CR/LF/boşluk içeren yol HTTP başlığı ekleyemez.
    if (!url_allowed(url, true) || !split_http_url(url, host, port, path) || !ipv4_parse(host, ip)) {
        r.err = "Geçersiz yerel adres: " + url;
        return r;
    }
    if (!sock_init()) return r.err = "Winsock başlatılamadı", r;
    const sock_t s = tcp_connect(ip, port, timeoutMs);
    if (s == kBadSock) return r.err = "Modeme bağlanılamadı: " + host + ":" + std::to_string(port), r;
    sock_recv_timeout(s, timeoutMs);
    std::string req = method + " " + path + " HTTP/1.1\r\nHost: " + host + ":" + std::to_string(port) +
                      "\r\nConnection: close\r\nUser-Agent: PPL/3.4 UPnP/1.1\r\n";
    for (const auto& h : headers) req += h + "\r\n";
    if (!body.empty() || method == "POST") req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    req += "\r\n" + body;
    const auto fd = static_cast<decltype(::socket(0, 0, 0))>(s);
    for (std::size_t sent = 0; sent < req.size();) {
        const auto n = ::send(fd, req.data() + sent, static_cast<int>(req.size() - sent), 0);
        if (n <= 0) {
            sock_close(s);
            return r.err = "Modeme istek gönderilemedi", r;
        }
        sent += static_cast<std::size_t>(n);
    }
    std::string resp;
    char buf[8192];
    for (;;) {
        const auto n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        resp.append(buf, static_cast<std::size_t>(n));
        if (resp.size() > (1u << 20)) break;  // 1 MB üstü modem yanıtı beklenmez
    }
    sock_close(s);
    const std::size_t sp = resp.find(' '), hdrEnd = resp.find("\r\n\r\n");
    if (resp.rfind("HTTP/", 0) != 0 || sp == std::string::npos || hdrEnd == std::string::npos)
        return r.err = "Modemden geçersiz HTTP yanıtı", r;
    r.status = std::atoi(resp.c_str() + sp + 1);
    std::string head = resp.substr(0, hdrEnd);
    for (auto& ch : head) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    r.body = resp.substr(hdrEnd + 4);
    if (head.find("transfer-encoding: chunked") != std::string::npos) {  // bazı modemler parçalı gönderir
        std::string out;
        std::size_t p = 0;
        while (p < r.body.size()) {
            const std::size_t le = r.body.find("\r\n", p);
            if (le == std::string::npos) break;
            const std::size_t n = std::strtoul(r.body.substr(p, le - p).c_str(), nullptr, 16);
            if (n == 0) break;
            out += r.body.substr(le + 2, n);
            p = le + 2 + n + 2;
        }
        r.body = out;
    }
    return r;
}

} // namespace hl
