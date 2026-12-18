// net.h — HTTPS istemcisi (Windows: WinHTTP, Linux: çalışma anında dlopen ile libcurl; derleme bağımlılığı yok).
// Yalnızca launcher'da ve yalnızca kullanıcı bir işlem başlattığında (buton, OYNA öncesi) kullanılır; oyun sürecine girmez.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

struct HttpResult {
    int         status = 0;  // HTTP durum kodu; 0 = bağlantı hatası
    std::string body;
    std::string err;
    bool ok() const { return status >= 200 && status < 300; }
};

// headers: "Ad: değer" satırları.
HttpResult http_get(const std::string& url, const std::vector<std::string>& headers = {});
HttpResult http_post(const std::string& url, const std::string& body, const std::string& contentType,
                     const std::vector<std::string>& headers = {});
// PUT / DELETE gibi diğer yöntemler. body boşsa ve contentType boşsa gövde gönderilmez.
HttpResult http_send(const std::string& method, const std::string& url, const std::string& body,
                     const std::string& contentType, const std::vector<std::string>& headers = {});

// v6.2 ağ politikası (her istekte uygulanır): yalnızca https (http yalnızca localhost/özel IPv4), TLS doğrulaması
// her zaman açık, yönlendirmeler elle izlenir (en çok 5, https dışına ve pinHost dışına çıkamaz, ana makine değişirse
// Authorization başlığı düşer), yanıt gövdesi sınırlı (bellek 64 MB, dosya 1 GB ya da maxBytes).
struct NetPolicy {
    std::string pinHost;       // boş değilse her adres (yönlendirmeler dahil) bu alan adı ya da alt alanı olmalı
    std::size_t maxBytes = 0;  // 0 = varsayılan sınır
};
constexpr std::size_t kNetMaxMemBody = 64u << 20;
constexpr std::size_t kNetMaxFileBody = 1024u << 20;
constexpr int kNetMaxRedirects = 5;

// Yönlendirme adresini (göreli olabilir) mutlak yapar; çözülemezse "".
std::string net_resolve_location(const std::string& base, const std::string& location);
// İstek ya da yönlendirme hedefi politikaya uyuyor mu (err: neden). fromUrl boş değilse https -> http düşüşü reddedilir.
bool net_url_ok(const std::string& fromUrl, const std::string& url, const NetPolicy& pol, std::string& err);

// Dosyayı indirir (geçici dosya + yeniden adlandırma). sha1 boş değilse doğrular; uyuşmazsa dosya silinir.
// cancel true olursa yarıda bırakır. pol: alan adı sabitleme ve boyut sınırı (ör. yalnızca cdn.modrinth.com).
bool http_download(const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err,
                   const std::atomic<bool>* cancel = nullptr, const NetPolicy* pol = nullptr);

// v7.3 akış (radyo): gövde parça parça on_data'ya verilir, toplam süre/boyut sınırı yoktur (20 sn veri gelmezse kopar).
// on_header ilk veri parçasından önce son yanıtın her başlığı için bir kez çağrılır (ad küçük harf, değer kırpılmış).
// on_data false dönerse ya da cancel true olursa akış kapanır. Dönüş: HTTP durum kodu (0 = bağlantı hatası, err dolu).
struct StreamHandler {
    std::function<void(const std::string& name, const std::string& value)> on_header;
    std::function<bool(const char* p, std::size_t n)>                       on_data;
};
int http_stream(const std::string& url, const std::vector<std::string>& headers, const StreamHandler& h, std::string& err,
                const std::atomic<bool>* cancel = nullptr);

std::string url_encode(const std::string& s);  // RFC 3986 unreserved dışındakiler %XX
bool        net_available(std::string& err);    // Linux'ta libcurl yüklenebildi mi (Windows'ta her zaman true)

} // namespace hl
