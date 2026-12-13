// upnp.cpp — bkz. upnp.h
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX  // windows.h min/max makroları std::min/max ile çakışmasın
#endif
#endif
#include "upnp.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <random>

#include "secure.h"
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

using Fd = decltype(::socket(0, 0, 0));

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool send_udp(sock_t s, const std::string& ip, int port, const void* data, std::size_t n) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<std::uint16_t>(port));
    if (inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1) return false;
    return ::sendto(static_cast<Fd>(s), static_cast<const char*>(data), static_cast<int>(n), 0,
                    reinterpret_cast<const sockaddr*>(&a), sizeof(a)) == static_cast<int>(n);
}

// SSDP M-SEARCH: ilk yanıt veren IGD'nin LOCATION adresleri (tekrarsız).
std::vector<std::string> ssdp_discover(int waitMs) {
    std::vector<std::string> locs;
    const sock_t s = udp_open();
    if (s == kBadSock) return locs;
    sock_recv_timeout(s, 400);
    for (const char* st : {"urn:schemas-upnp-org:device:InternetGatewayDevice:1",
                           "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
                           "urn:schemas-upnp-org:service:WANIPConnection:1"}) {
        const std::string msg = std::string("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ") +
                                st + "\r\n\r\n";
        send_udp(s, "239.255.255.250", 1900, msg.data(), msg.size());
    }
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
    char buf[2048];
    while (std::chrono::steady_clock::now() < end) {
        const auto n = ::recv(static_cast<Fd>(s), buf, sizeof(buf) - 1, 0);
        if (n <= 0) {
            if (!locs.empty()) break;
            continue;
        }
        const std::string loc = ssdp_location(std::string(buf, static_cast<std::size_t>(n)));
        if (!loc.empty() && std::find(locs.begin(), locs.end(), loc) == locs.end()) locs.push_back(loc);
    }
    sock_close(s);
    return locs;
}

PlainHttp soap_call(const PortMap& m, const std::string& action,
                    const std::vector<std::pair<std::string, std::string>>& args) {
    return http_plain("POST", m.controlUrl,
                      {"Content-Type: text/xml; charset=\"utf-8\"",
                       "SOAPAction: \"" + m.serviceType + "#" + action + "\""},
                      upnp_soap(action, m.serviceType, args));
}

bool upnp_add(PortMap& m, std::string& err) {
    auto args = [&](int lease) {
        return std::vector<std::pair<std::string, std::string>>{
            {"NewRemoteHost", ""},
            {"NewExternalPort", std::to_string(m.externalPort)},
            {"NewProtocol", "TCP"},
            {"NewInternalPort", std::to_string(m.internalPort)},
            {"NewInternalClient", m.localIp},
            {"NewEnabled", "1"},
            {"NewPortMappingDescription", "PPL LAN"},
            {"NewLeaseDuration", std::to_string(lease)}};
    };
    PlainHttp r = soap_call(m, "AddPortMapping", args(m.leaseSec));
    if (r.status == 500 && xml_tag(r.body, "errorCode") == "725") {  // OnlyPermanentLeasesSupported
        m.leaseSec = 0;
        r = soap_call(m, "AddPortMapping", args(0));
    }
    if (r.status == 200) return true;
    const std::string code = xml_tag(r.body, "errorCode");
    err = r.status ? "UPnP AddPortMapping reddedildi (" + (code.empty() ? std::to_string(r.status) : code) + ")" : r.err;
    return false;
}

bool try_upnp(int internalPort, PortMap& m, std::string& err) {
    const std::vector<std::string> locs = ssdp_discover(2500);
    if (locs.empty()) return err = "Ağda UPnP destekli modem bulunamadı (modemde UPnP kapalı olabilir)", false;
    for (const auto& loc : locs) {
        const PlainHttp d = http_plain("GET", loc, {}, "");
        if (d.status != 200) continue;
        PortMap c;
        c.method = "upnp";
        if (!upnp_find_service(d.body, loc, c.controlUrl, c.serviceType)) continue;
        std::string host, path;
        int port = 0;
        split_http_url(c.controlUrl, host, port, path);
        c.gateway = host;
        if (!local_ip_toward(host, c.localIp)) continue;
        const PlainHttp ip = soap_call(c, "GetExternalIPAddress", {});
        c.externalIp = xml_tag(ip.body, "NewExternalIPAddress");
        c.internalPort = internalPort;
        // Önce aynı port; çakışırsa (718) rastgele yüksek portlar.
        std::mt19937 rng(static_cast<unsigned>(std::chrono::steady_clock::now().time_since_epoch().count()));
        for (int attempt = 0; attempt < 4; ++attempt) {
            c.externalPort = attempt == 0 ? internalPort : 30000 + static_cast<int>(rng() % 30000);
            std::string e;
            if (upnp_add(c, e)) {
                m = c;
                return true;
            }
            err = e;
            if (e.find("718") == std::string::npos) break;
        }
    }
    if (err.empty()) err = "UPnP modemi port yönlendirmeyi desteklemiyor";
    return false;
}

// ---- NAT-PMP (RFC 6886) ----
bool natpmp_req(const std::string& gw, const std::uint8_t* req, std::size_t n, std::uint8_t* resp, std::size_t want) {
    const sock_t s = udp_open();
    if (s == kBadSock) return false;
    bool ok = false;
    for (int timeout = 250; timeout <= 2000 && !ok; timeout *= 2) {
        sock_recv_timeout(s, timeout);
        if (!send_udp(s, gw, 5351, req, n)) break;
        sockaddr_in from{};
        socklen_t len = sizeof(from);
        const auto got = ::recvfrom(static_cast<Fd>(s), reinterpret_cast<char*>(resp), static_cast<int>(want), 0,
                                    reinterpret_cast<sockaddr*>(&from), &len);
        ok = got >= static_cast<int>(want) && resp[0] == 0 && resp[1] == req[1] + 128 && resp[2] == 0 && resp[3] == 0;
    }
    sock_close(s);
    return ok;
}

bool natpmp_map(PortMap& m, int lifetime) {
    const std::uint8_t req[12] = {0, 2, 0, 0,
                                  static_cast<std::uint8_t>(m.internalPort >> 8), static_cast<std::uint8_t>(m.internalPort),
                                  static_cast<std::uint8_t>(m.externalPort >> 8), static_cast<std::uint8_t>(m.externalPort),
                                  static_cast<std::uint8_t>(lifetime >> 24), static_cast<std::uint8_t>(lifetime >> 16),
                                  static_cast<std::uint8_t>(lifetime >> 8), static_cast<std::uint8_t>(lifetime)};
    std::uint8_t resp[16];
    if (!natpmp_req(m.gateway, req, sizeof(req), resp, sizeof(resp))) return false;
    if (lifetime) m.externalPort = (resp[10] << 8) | resp[11];
    return true;
}

bool try_natpmp(int internalPort, PortMap& m, std::string& err) {
    PortMap c;
    c.method = "natpmp";
    if (!default_gateway(c.gateway)) return err = "Varsayılan ağ geçidi bulunamadı", false;
    const std::uint8_t req[2] = {0, 0};
    std::uint8_t resp[12];
    if (!natpmp_req(c.gateway, req, sizeof(req), resp, sizeof(resp)))
        return err = "Modem NAT-PMP desteklemiyor", false;
    c.externalIp = ipv4_str((std::uint32_t(resp[8]) << 24) | (resp[9] << 16) | (resp[10] << 8) | resp[11]);
    local_ip_toward(c.gateway, c.localIp);
    c.internalPort = internalPort;
    c.externalPort = internalPort;
    if (!natpmp_map(c, c.leaseSec)) return err = "NAT-PMP port eşlemesi reddedildi", false;
    m = c;
    return true;
}

} // namespace

std::string ssdp_location(const std::string& response) {
    std::size_t p = 0;
    while (p < response.size()) {
        std::size_t e = response.find("\r\n", p);
        if (e == std::string::npos) e = response.size();
        const std::string line = response.substr(p, e - p);
        if (lower(line.substr(0, 9)) == "location:") {
            std::string v = line.substr(9);
            v.erase(0, v.find_first_not_of(" \t"));
            v.erase(v.find_last_not_of(" \t") + 1);
            // v6.2: yalnızca yerel ağdaki (özel IPv4) modem; kontrol karakteri/CRLF içeren adres reddedilir.
            return v.rfind("http://", 0) == 0 && url_allowed(v, true) ? v : "";
        }
        p = e + 2;
    }
    return "";
}

std::string xml_tag(const std::string& xml, const std::string& tag) {
    // <tag> ya da <ns:tag> ; yalnızca ilk eşleşme
    std::size_t p = 0;
    while ((p = xml.find('<', p)) != std::string::npos) {
        const std::size_t close = xml.find('>', p);
        if (close == std::string::npos) return "";
        std::string name = xml.substr(p + 1, close - p - 1);
        const std::size_t sp = name.find_first_of(" \t\r\n/");
        if (sp != std::string::npos) name = name.substr(0, sp);
        const std::size_t colon = name.find(':');
        const std::string local = colon == std::string::npos ? name : name.substr(colon + 1);
        if (local == tag && xml[close - 1] != '/') {
            const std::size_t end = xml.find("</" + name, close);
            if (end == std::string::npos) return "";
            std::string v = xml.substr(close + 1, end - close - 1);
            v.erase(0, v.find_first_not_of(" \t\r\n"));
            v.erase(v.find_last_not_of(" \t\r\n") + 1);
            return v;
        }
        p = close;
    }
    return "";
}

bool upnp_find_service(const std::string& xml, const std::string& location, std::string& controlUrl,
                       std::string& serviceType) {
    const char* wanted[] = {"urn:schemas-upnp-org:service:WANIPConnection:2", "urn:schemas-upnp-org:service:WANIPConnection:1",
                            "urn:schemas-upnp-org:service:WANPPPConnection:1"};
    for (const char* type : wanted) {
        std::size_t p = 0;
        while ((p = xml.find("<service>", p)) != std::string::npos) {
            const std::size_t e = xml.find("</service>", p);
            if (e == std::string::npos) break;
            const std::string block = xml.substr(p, e - p);
            p = e;
            if (xml_tag(block, "serviceType") != type) continue;
            std::string ctl = xml_tag(block, "controlURL");
            if (ctl.empty()) continue;
            if (ctl.rfind("http://", 0) != 0) {
                std::string base = xml_tag(xml, "URLBase");
                if (base.empty()) base = location;
                std::string host, path;
                int port = 80;
                if (!split_http_url(base, host, port, path)) return false;
                ctl = "http://" + host + ":" + std::to_string(port) + (ctl[0] == '/' ? "" : "/") + ctl;
            }
            // v6.2: kontrol adresi, açıklamayı veren modemin kendisinde olmalı (SSRF / başlık ekleme yok).
            if (!url_allowed(ctl, true) || url_host(ctl) != url_host(location)) return false;
            controlUrl = ctl;
            serviceType = type;
            return true;
        }
    }
    return false;
}

std::string upnp_soap(const std::string& action, const std::string& serviceType,
                      const std::vector<std::pair<std::string, std::string>>& args) {
    std::string s = "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                    "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:" +
                    action + " xmlns:u=\"" + serviceType + "\">";
    for (const auto& [k, v] : args) s += "<" + k + ">" + v + "</" + k + ">";
    return s + "</u:" + action + "></s:Body></s:Envelope>\r\n";
}

bool portmap_open(int internalPort, PortMap& out, MapFail& fail, std::string& err) {
    fail = MapFail::None;
    if (!sock_init()) return fail = MapFail::NoGateway, err = "Ağ başlatılamadı", false;
    std::string e1, e2;
    PortMap m;
    const bool ok = try_upnp(internalPort, m, e1) || try_natpmp(internalPort, m, e2);
    if (!ok) {
        fail = (e1.find("bulunamadı") != std::string::npos && e2.find("desteklemiyor") != std::string::npos) ||
                       e2.find("bulunamadı") != std::string::npos
                   ? MapFail::NoGateway
                   : MapFail::Refused;
        err = e1 + (e2.empty() ? "" : "; " + e2);
        return false;
    }
    std::uint32_t ext = 0;
    if (!ipv4_parse(m.externalIp, ext) || ipv4_not_public(ext)) {
        portmap_close(m);
        fail = MapFail::Cgnat;
        err = "Modemin dış adresi (" + (m.externalIp.empty() ? std::string("?") : m.externalIp) +
              ") internete açık değil: internet sağlayıcın CGNAT kullanıyor ya da modem başka bir modemin arkasında";
        return false;
    }
    out = m;
    return true;
}

bool portmap_renew(PortMap& m, std::string& err) {
    if (m.method == "upnp") return upnp_add(m, err);
    if (m.method == "natpmp") return natpmp_map(m, m.leaseSec) || (err = "NAT-PMP yenilenemedi", false);
    return true;  // manual: modemde elle açılmış
}

void portmap_close(const PortMap& m) {
    if (m.method == "upnp") {
        soap_call(m, "DeletePortMapping",
                  {{"NewRemoteHost", ""}, {"NewExternalPort", std::to_string(m.externalPort)}, {"NewProtocol", "TCP"}});
    } else if (m.method == "natpmp") {
        PortMap c = m;
        c.externalPort = 0;
        natpmp_map(c, 0);
    }
}

} // namespace hl
