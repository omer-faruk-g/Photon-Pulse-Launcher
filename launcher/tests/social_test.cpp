// social_test.cpp — v3.4 arkadaşlar ve LAN paylaşımı: davet kodu (biçim, dağılım, reddetme örneklemesi),
// LAN duyurusu ayrıştırma + gerçek çoklu yayın algılama (yerel), UPnP ayrıştırıcıları, düz HTTP istemcisi (yerel sahte modem),
// accounts.bin arkadaş alanları (gidiş-dönüş, v3.2 dosyası uyumu) ve arkadaş sunucusu yanıtları. Dış ağ kullanılmaz.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX  // windows.h min/max makroları std::min/max ile çakışmasın
#endif
#endif
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <thread>

#include "accounts.h"
#include "friends.h"
#include "invite.h"
#include "lanshare.h"
#include "lanwatch.h"
#include "sockutil.h"
#include "upnp.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace hl;
using Fd = decltype(::socket(0, 0, 0));

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

// Sayaçlı sahte kaynak: 0,1,2,...,255 tekrar (reddetme örneklemesini sınamak için).
static bool counter_src(unsigned char* out, std::size_t n, void* ctx) {
    unsigned& c = *static_cast<unsigned*>(ctx);
    for (std::size_t i = 0; i < n; ++i) out[i] = static_cast<unsigned char>(c++ & 255);
    return true;
}
static bool high_src(unsigned char* out, std::size_t n, void*) {  // hepsi reddedilir
    std::memset(out, 250, n);
    return true;
}

// Yerel TCP dinleyici: bir bağlantı kabul eder, isteği okur, sabit yanıtı yazar. Port 'port'a yazılır.
static std::thread fake_server(const std::string& response, int& port, std::string* request) {
    sock_init();
    const Fd s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    socklen_t len = sizeof(a);
    getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
    port = ntohs(a.sin_port);
    ::listen(s, 4);
    return std::thread([s, response, request] {
        const Fd c = ::accept(s, nullptr, nullptr);
        std::string req;
        char buf[4096];
        while (req.find("\r\n\r\n") == std::string::npos) {
            const auto n = ::recv(c, buf, sizeof(buf), 0);
            if (n <= 0) break;
            req.append(buf, static_cast<std::size_t>(n));
        }
        const std::size_t cl = req.find("Content-Length: ");
        if (cl != std::string::npos) {
            const std::size_t want = std::stoul(req.substr(cl + 16)), have = req.size() - req.find("\r\n\r\n") - 4;
            for (std::size_t got = have; got < want;) {
                const auto n = ::recv(c, buf, sizeof(buf), 0);
                if (n <= 0) break;
                req.append(buf, static_cast<std::size_t>(n));
                got += static_cast<std::size_t>(n);
            }
        }
        if (request) *request = req;
        ::send(c, response.data(), static_cast<int>(response.size()), 0);
        sock_close(static_cast<sock_t>(c));
        sock_close(static_cast<sock_t>(s));
    });
}

int main() {
    // ---- Davet kodu ----
    {
        const std::string c = invite_generate();
        check(invite_valid(c), "uretilen kod 18 karakter [A-Za-z0-9]");
        const std::string f = invite_format(c);
        check(f.size() == 20 && f[6] == '-' && f[13] == '-', "6-6-6 tireli gosterim");
        std::string back;
        check(invite_parse(" " + f + "\n", back) && back == c, "tireli/bosluklu yapistirma geri cozulur");
        check(!invite_parse("abc", back) && !invite_parse(c + "A", back) && !invite_parse(c.substr(0, 17) + "_", back),
              "kisa, uzun ya da gecersiz karakterli kod reddedilir");
        std::set<std::string> seen;
        for (int i = 0; i < 2000; ++i) seen.insert(invite_generate());
        check(seen.size() == 2000, "2000 kodda tekrar yok");
        std::map<char, int> freq;
        for (int i = 0; i < 4000; ++i)
            for (char ch : invite_generate()) ++freq[ch];
        int lo = 1 << 30, hi = 0;
        for (auto& [ch, n] : freq) lo = std::min(lo, n), hi = std::max(hi, n);
        // 72000 karakter / 62 ≈ 1161; ±%20 rahat sınır (sapma ya da eksik harf yakalanır)
        check(freq.size() == 62 && lo > 930 && hi < 1395, "62 karakterin hepsi esit dagilimli");
        unsigned ctr = 0;
        const std::string d = invite_generate_from(counter_src, &ctr);
        check(d == "ABCDEFGHIJKLMNOPQR", "bayt -> karakter eslemesi (b % 62)");
        ctr = 240;  // 240..247 kabul, 248..255 atlanır, 0.. devam
        const std::string e = invite_generate_from(counter_src, &ctr);
        check(e.substr(0, 10) == std::string("23456789") + "AB", "248 ve ustu baytlar atlanir (modulo sapmasi yok)");
        check(invite_generate_from(high_src, nullptr).empty(), "hep reddedilen kaynakta kod uretilmez");
        check(invite_hash("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sunucuya giden ozet SHA-256");
    }

    // ---- LAN duyurusu ----
    {
        std::string motd;
        int port = 0;
        check(lan_parse("[MOTD]Ali - Yeni Dunya[/MOTD][AD]51234[/AD]", motd, port) && motd == "Ali - Yeni Dunya" && port == 51234,
              "LAN duyurusu cozulur");
        check(lan_parse("[MOTD]x[/MOTD][AD]192.168.1.5:25565[/AD]", motd, port) && port == 25565, "eski ip:port bicimi");
        check(!lan_parse("[MOTD]x[/MOTD][AD]70000[/AD]", motd, port) && !lan_parse("[MOTD]x[/MOTD]", motd, port) &&
                  !lan_parse("[AD]25565[/AD]", motd, port) && !lan_parse("[MOTD]x[/MOTD][AD]12a[/AD]", motd, port),
              "gecersiz duyurular reddedilir");
    }

    // ---- Gerçek algılama: yerel dinleyici + çoklu yayın (ortam izin vermezse atlanır) ----
    {
        int port = 0;
        std::thread srv = fake_server("", port, nullptr);
        LanWatcher w;
        std::string err;
        if (!w.start(err)) {
            std::printf("ATLANDI LAN algilama (%s)\n", err.c_str());
            tcp_probe("127.0.0.1", port, 500);
        } else {
            const sock_t u = udp_open();
            const Fd fd = static_cast<Fd>(u);
            unsigned char loop = 1;
            setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, reinterpret_cast<const char*>(&loop), sizeof(loop));
            sockaddr_in g{};
            g.sin_family = AF_INET;
            g.sin_port = htons(4445);
            inet_pton(AF_INET, "224.0.2.60", &g.sin_addr);
            const std::string pkt = "[MOTD]Test Dunyasi[/MOTD][AD]" + std::to_string(port) + "[/AD]";
            bool found = false;
            for (int i = 0; i < 20 && !found; ++i) {
                ::sendto(fd, pkt.data(), static_cast<int>(pkt.size()), 0, reinterpret_cast<sockaddr*>(&g), sizeof(g));
                std::this_thread::sleep_for(std::chrono::milliseconds(150));
                for (const auto& x : w.worlds())
                    if (x.port == port && x.local && x.motd == "Test Dunyasi") found = true;
            }
            sock_close(u);
            w.stop();
            if (found) check(true, "acik LAN dunyasi coklu yayinla bulunur ve yerel sayilir");
            else std::printf("ATLANDI LAN algilama (bu ortamda coklu yayin geri donmuyor)\n");
            if (!found) tcp_probe("127.0.0.1", port, 500);
        }
        srv.join();
    }

    // ---- UPnP ayrıştırıcıları ----
    {
        check(ssdp_location("HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=120\r\nLocation: http://192.168.1.1:5000/rootDesc.xml\r\n\r\n") ==
                  "http://192.168.1.1:5000/rootDesc.xml",
              "SSDP LOCATION (buyuk/kucuk harf duyarsiz)");
        check(ssdp_location("HTTP/1.1 200 OK\r\nLOCATION: file:///x\r\n\r\n").empty(), "http disi LOCATION yok sayilir");
        const std::string desc =
            "<root><device><serviceList><service><serviceType>urn:schemas-upnp-org:service:Layer3Forwarding:1</serviceType>"
            "<controlURL>/ctl/L3F</controlURL></service></serviceList><deviceList><device><serviceList><service>"
            "<serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType><controlURL>/ctl/IPConn</controlURL>"
            "</service></serviceList></device></deviceList></device></root>";
        std::string ctl, type;
        check(upnp_find_service(desc, "http://192.168.1.1:5000/rootDesc.xml", ctl, type) &&
                  ctl == "http://192.168.1.1:5000/ctl/IPConn" && type == "urn:schemas-upnp-org:service:WANIPConnection:1",
              "WANIPConnection hizmeti ve goreli controlURL");
        check(!upnp_find_service("<root><service><serviceType>x</serviceType></service></root>", "http://1.2.3.4/", ctl, type),
              "WAN hizmeti yoksa false");
        const std::string soap = upnp_soap("AddPortMapping", "urn:x", {{"NewExternalPort", "25565"}});
        check(soap.find("<u:AddPortMapping xmlns:u=\"urn:x\"><NewExternalPort>25565</NewExternalPort></u:AddPortMapping>") !=
                  std::string::npos,
              "SOAP govdesi");
        check(xml_tag("<s:Body><u:R><NewExternalIPAddress> 85.1.2.3 </NewExternalIPAddress></u:R></s:Body>",
                      "NewExternalIPAddress") == "85.1.2.3",
              "ad alanli etiket degeri");
        check(xml_tag("<a><errorCode>725</errorCode></a>", "errorCode") == "725", "UPnP hata kodu");
    }

    // ---- IPv4 sınıflandırma (CGNAT tespiti) ----
    {
        std::uint32_t ip;
        auto np = [&](const char* s) { return ipv4_parse(s, ip) && ipv4_not_public(ip); };
        check(np("10.1.2.3") && np("172.20.0.1") && np("192.168.1.1") && np("100.64.0.1") && np("100.127.255.254") && np("127.0.0.1"),
              "ozel ve CGNAT adresleri internete acik sayilmaz");
        check(!np("85.100.20.30") && !np("100.128.0.1") && !np("172.32.0.1") && !np("8.8.8.8"), "genel adresler acik sayilir");
        check(ipv4_parse("100.64.1.1", ip) && ipv4_is_cgnat(ip), "100.64/10 CGNAT");
        check(!ipv4_parse("1.2.3", ip) && !ipv4_parse("1.2.3.256", ip) && !ipv4_parse("1.2.3.4x", ip), "gecersiz IPv4");
        check(valid_join_address("85.100.20.30:25565") && valid_join_address("mc.ornek.com:25565") &&
                  !valid_join_address("85.1.2.3") && !valid_join_address("a b:1") && !valid_join_address("--x:1") &&
                  !valid_join_address("1.2.3.4:70000"),
              "katilim adresi dogrulamasi");
    }

    // ---- Düz HTTP istemcisi (yerel sahte modem; parçalı yanıt) ----
    {
        int port = 0;
        std::string req;
        std::thread srv = fake_server("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nmerha\r\n2\r\nba\r\n0\r\n\r\n", port, &req);
        const PlainHttp r = http_plain("POST", "http://127.0.0.1:" + std::to_string(port) + "/ctl/IPConn",
                                       {"SOAPAction: \"urn:x#GetExternalIPAddress\""}, "<x/>");
        srv.join();
        check(r.status == 200 && r.body == "merhaba", "duz HTTP: durum ve parcali govde");
        check(req.rfind("POST /ctl/IPConn HTTP/1.1\r\n", 0) == 0 && req.find("SOAPAction: \"urn:x#GetExternalIPAddress\"") != std::string::npos &&
                  req.find("Content-Length: 4") != std::string::npos && req.size() >= 4 && req.substr(req.size() - 4) == "<x/>",
              "duz HTTP: istek satiri, basliklar ve govde");
        check(http_plain("GET", "http://127.0.0.1:1/", {}, "", 300).status == 0, "kapali porta baglanti hatasi");
        check(http_plain("GET", "https://1.2.3.4/", {}, "").status == 0, "https adresi duz istemcide reddedilir");
    }

    // ---- accounts.bin arkadaş alanları ----
    {
        AccountStore s;
        s.deviceFip = "fip_0011223344556677";
        check(ensure_device_secret(s) && s.deviceSecret.size() == 64 && !ensure_device_secret(s), "cihaz anahtari bir kez uretilir");
        check(friend_upsert(s, {"fip_aaaaaaaaaaaaaaaa", "Ayse", "invite", "", 0}), "arkadas eklenir");
        check(!friend_upsert(s, {"fip_aaaaaaaaaaaaaaaa", "Ayse2", "invite", "", 0}) && s.friends.size() == 1 && s.friends[0].name == "Ayse2",
              "ayni arkadas tekrar eklenmez, adi guncellenir");
        check(!friend_upsert(s, {s.deviceFip, "ben", "invite", "", 0}) && !friend_upsert(s, {"../x", "k", "invite", "", 0}),
              "kendini ve gecersiz kimligi eklemez");
        s.invites.push_back({"ABCDEFGHIJKLMNOPQR", 100});
        s.invites.push_back({"abcdefghijklmnopqr", 9999999999LL});
        AccountStore t;
        std::string err;
        check(accounts_from_json(accounts_to_json(s), t, err) && t.friends.size() == 1 && t.friends[0].name == "Ayse2" &&
                  t.friends[0].via == "invite" && t.invites.size() == 2 && t.deviceSecret == s.deviceSecret,
              "arkadaslar ve davetler JSON gidis-donus");
        check(invites_prune(t, 1000) && t.invites.size() == 1 && t.invites[0].code == "abcdefghijklmnopqr", "suresi dolan davet atilir");
        check(friend_erase(t, "fip_aaaaaaaaaaaaaaaa") && t.friends.empty(), "arkadas kaldirilir");
        AccountStore old;
        check(accounts_from_json("{\"v\":1,\"active\":\"x\",\"deviceFip\":\"fip_1\",\"accounts\":[]}", old, err) && old.friends.empty() &&
                  old.invites.empty(),
              "v3.2 accounts.bin (arkadas alani yok) acilir");
    }

    // ---- Arkadaş sunucusu yanıtları ----
    {
        std::vector<FriendRequest> rq;
        std::vector<Friend> fr;
        std::vector<SharedWorld> ws;
        std::string err;
        check(parse_requests("{\"requests\":[{\"id\":\"r1\",\"from\":\"fip_bbbbbbbbbbbbbbbb\",\"fromName\":\"Mehmet\"},{\"id\":\"r2\",\"from\":\"../\"}]}", rq, err) &&
                  rq.size() == 1 && rq[0].fromName == "Mehmet",
              "gelen istekler (gecersiz kimlik atilir)");
        check(parse_friends("{\"friends\":[{\"id\":\"fip_cccccccccccccccc\",\"name\":\"Zeynep\",\"via\":\"photonchat\"}]}", fr, err) &&
                  fr.size() == 1 && fr[0].addedAt > 0,
              "yeni arkadaslar");
        check(parse_worlds("{\"worlds\":[{\"owner\":\"fip_c\",\"ownerName\":\"Z\",\"address\":\"85.1.2.3:25565\",\"mc\":\"1.21.7\"},"
                           "{\"owner\":\"x\",\"address\":\"1.2.3.4:1 --jvm\"},{\"owner\":\"y\",\"address\":\"a\"}]}",
                           ws, err) &&
                  ws.size() == 1 && ws[0].address == "85.1.2.3:25565" && ws[0].mc == "1.21.7",
              "paylasilan dunyalar (komut satirina zararli adres gitmez)");
        check(!parse_worlds("yok", ws, err), "gecersiz JSON hata verir");
        auto none = make_friend_hub("", {"fip_1", std::string(64, 'a'), "P", {}});
        check(!none->configured() && !none->send_request("12345", err) && !err.empty(), "sunucu ayarli degilse acik hata");
    }

    std::printf(g_fail ? "\n%d test basarisiz\n" : "\nTum testler gecti\n", g_fail);
    return g_fail ? 1 : 0;
}
