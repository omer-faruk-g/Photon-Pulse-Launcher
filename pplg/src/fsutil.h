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

} // namespace pplg
