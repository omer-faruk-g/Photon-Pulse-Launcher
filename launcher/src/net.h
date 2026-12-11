// net.h — HTTPS istemcisi (Windows: WinHTTP, Linux: çalışma anında dlopen ile libcurl; derleme bağımlılığı yok).
// Yalnızca launcher'da ve yalnızca kullanıcı bir işlem başlattığında (buton, OYNA öncesi) kullanılır; oyun sürecine girmez.
#pragma once
#include <atomic>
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

// Dosyayı indirir (geçici dosya + yeniden adlandırma). sha1 boş değilse doğrular; uyuşmazsa dosya silinir.
// cancel true olursa yarıda bırakır.
bool http_download(const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err,
                   const std::atomic<bool>* cancel = nullptr);

std::string url_encode(const std::string& s);  // RFC 3986 unreserved dışındakiler %XX
bool        net_available(std::string& err);    // Linux'ta libcurl yüklenebildi mi (Windows'ta her zaman true)

} // namespace hl
