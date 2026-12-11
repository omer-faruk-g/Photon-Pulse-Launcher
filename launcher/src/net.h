// net.h — tek HTTPS POST (Modrinth sorgusu) ve URL'yi kullanıcının varsayılan tarayıcısında açma.
// Geliştirici API anahtarı ya da launcher'a ait sunucu yok: istek doğrudan kullanıcının PC'sinden herkese açık API'ye gider.
// Windows: WinHTTP (sistem proxy'si). Linux: PATH'teki curl (ek kütüphane yok).
#pragma once
#include <string>

namespace hl {

// https://<host><path> adresine JSON gövdeyle POST. 2xx ise yanıt gövdesi out'a; değilse false + err.
// Bloklar (en çok ~20 sn): yalnızca arka plan iş parçacığından çağır.
bool https_post_json(const std::string& host, const std::string& path, const std::string& body, std::string& out,
                     std::string& err);

// URL'yi varsayılan tarayıcıda açar (Windows: ShellExecute, Linux: xdg-open). Yalnızca https:// kabul edilir.
bool open_in_browser(const std::string& url, std::string& err);

} // namespace hl
