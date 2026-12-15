// fsutil.h — pplg dosya yardımcıları: UTF-8 yollar, sınırlı okuma, düşük öncelik.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

namespace pplg {

namespace fs = std::filesystem;

fs::path    from_utf8(const std::string& s);
std::string to_utf8(const fs::path& p);
std::string lower(std::string s);
std::string ext_lower(const fs::path& p);  // ".jar" gibi, küçük harf

// En çok maxBytes okur; dosya daha büyükse ya da okunamazsa false.
bool read_file(const fs::path& p, std::string& out, std::uintmax_t maxBytes);

// Süreci arka plan önceliğine alır (Windows BELOW_NORMAL + arka plan G/Ç, Linux nice 10). Oyun açılırsa da
// launcher pplg'yi zaten kapatır; bu yalnızca tarama sırasında masaüstünü akıcı tutar.
void lower_priority();

// v6.4: p, base'in içinde mi (ya da kendisi mi)? İki yol da mutlak/kanonik biçime çevrilir (".." ve sembolik bağlar
// çözülür). OS motorunun (Defender/ClamAV) bildirdiği yol tarama hedefi dışındaysa bulgu yok sayılır.
bool path_inside(const fs::path& base, const fs::path& p);

// v6.4: Windows komut satırı için tek argümanı CommandLineToArgvW kurallarıyla tırnaklar (sondaki ters eğik çizgiler
// ve gömülü tırnak doğru kaçar). Böylece "C:\klasor\" gibi bir hedef sonraki argümanları yutamaz.
std::wstring quote_windows_arg(const std::wstring& a);

// v7.0 macOS: dosyanın com.apple.quarantine genişletilmiş özniteliği (Gatekeeper'ın "internetten indirildi" işareti).
// Yoksa ya da macOS değilse false. pplg bu işareti hiçbir zaman silmez.
bool quarantine_attr(const fs::path& p, std::string& value);

} // namespace pplg
