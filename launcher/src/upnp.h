// upnp.h — v3.4 LAN dünyasını internete açma: modemde port yönlendirme (yalnızca UPnP kararı, relay yok).
// Sıra: UPnP IGD (SSDP keşfi + SOAP AddPortMapping, WANIPConnection:1/2 ya da WANPPPConnection:1),
// olmazsa NAT-PMP (RFC 6886, ağ geçidi UDP 5351). Eşleme kiralıktır (1 saat) ve paylaşım sürerken yenilenir;
// launcher çökse bile modem eşlemeyi kendiliğinden düşürür. Paylaşım bitince eşleme silinir.
// Modemin verdiği dış IP özel/CGNAT aralığındaysa dünya internetten erişilemez: açıkça CGNAT hatası döner.
#pragma once
#include <string>
#include <vector>

namespace hl {

enum class MapFail { None, NoGateway, Refused, Cgnat };

struct PortMap {
    std::string method;          // "upnp" | "natpmp" | "manual"
    std::string controlUrl, serviceType;  // UPnP
    std::string gateway;         // NAT-PMP ağ geçidi / UPnP modem IP'si
    std::string localIp, externalIp;
    int         internalPort = 0, externalPort = 0;
    int         leaseSec = 3600;
    bool active() const { return externalPort > 0 && !externalIp.empty(); }
    std::string address() const { return externalIp + ":" + std::to_string(externalPort); }
};

// Bloklayan çağrı (en fazla ~10 sn): arka plan iş parçacığında çalıştırılmalı. fail neden başarısız olduğunu söyler.
bool portmap_open(int internalPort, PortMap& out, MapFail& fail, std::string& err);
bool portmap_renew(PortMap& m, std::string& err);  // aynı eşlemeyi yeniden kiralar
void portmap_close(const PortMap& m);              // hatalar yok sayılır (modem zaten düşürecek)

// ---- Test edilebilir ayrıştırıcılar ----
std::string ssdp_location(const std::string& response);  // SSDP yanıtındaki LOCATION başlığı ("" yoksa)
// Cihaz açıklamasından WAN bağlantı hizmetini bulur. controlURL göreliyse base (LOCATION) ile birleştirilir.
bool upnp_find_service(const std::string& xml, const std::string& location, std::string& controlUrl,
                       std::string& serviceType);
std::string upnp_soap(const std::string& action, const std::string& serviceType,
                      const std::vector<std::pair<std::string, std::string>>& args);
std::string xml_tag(const std::string& xml, const std::string& tag);  // ilk <tag>...</tag> (ad alanı öneki yok sayılır)

} // namespace hl
