// secure.h — v6.2 güvenlik duvarları: dışarıdan gelen dosya adı/yolu, adres, JVM argümanı ve kısa komut denetimleri,
// günlük maskesi. Tek yerde toplanır; katalog, mağaza, modpack, sürüm kurulumu ve başlatma bunları çağırır.
// Kural: şüpheli girdi düzeltilmez, reddedilir (yalnızca günlük maskesi metni değiştirir).
#pragma once

#include <filesystem>
#include <string>

namespace hl {
namespace fs = std::filesystem;

// Tek yol parçası (dosya ya da klasör adı): boş değil, en çok 255 bayt, kontrol karakteri ve / \ : * ? " < > | yok,
// "." / ".." değil, nokta ya da boşlukla bitmez, Windows aygıt adı değil (CON, NUL, COM1, LPT1... uzantılı da).
bool safe_name(const std::string& name);

// Göreli yol ("mods/a.jar"): mutlak değil (/x, \x, C:..., \\sunucu), ".." parçası yok, her parça safe_name.
// Ayırıcı / ya da \ olabilir. En çok 1024 bayt.
bool safe_rel_path(const std::string& rel);

// base altına göreli yol ekler; yol güvensizse ya da sembolik bağlarla base dışına çıkıyorsa boş yol döner.
fs::path safe_join(const fs::path& base, const std::string& rel);

// p, base'in içinde mi (sembolik bağlar ve ".." çözülerek; henüz olmayan parçalar sözcüksel).
bool path_within(const fs::path& base, const fs::path& p);

// Adres denetimi: boşluk/kontrol karakteri yok, kullanıcı bilgisi (@) yok, ana makine boş değil.
// allowLocalHttp: http yalnızca 127.0.0.1/localhost ve özel IPv4 (10/8, 172.16/12, 192.168/16) için.
bool url_allowed(const std::string& url, bool allowLocalHttp = true);
std::string url_host(const std::string& url);  // küçük harf, port olmadan; geçersizse ""
// host == suffix ya da ".suffix" ile biter (ör. cdn.modrinth.com, "modrinth.com").
bool host_matches(const std::string& host, const std::string& suffix);

// Sürüm JSON'undan gelen JVM argümanı: ajan/yerel kütüphane yükleyen ya da çökme anında komut çalıştıran bayraklar
// (-javaagent, -agentpath, -agentlib, -Xbootclasspath, -XX:OnError, -XX:OnOutOfMemoryError, -Xrun, -Xdebug...) reddedilir.
bool jvm_arg_allowed(const std::string& arg);

// Katalog paketinden gelen kısa komut: yönetici/ekonomi/yıkıcı sunucu komutları (op, ban, pay, give, execute, stop...)
// ve § biçim kodu reddedilir. Kullanıcının kendi yazdığı komutlara uygulanmaz. why: reddetme nedeni.
bool pack_quick_cmd_safe(const std::string& cmd, std::string* why = nullptr);

// Günlük maskesi: Bearer jetonları, --accessToken değeri, JWT'ler ve bilinen gizli JSON/form alanları (access_token,
// refresh_token, accessToken, mcToken, msRefresh, secret, mineskinKey, apiKey, clientToken, password) "***" olur.
std::string redact_secrets(const std::string& text);

} // namespace hl
