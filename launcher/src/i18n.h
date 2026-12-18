// i18n.h — launcher arayüz dili. Kaynak dil Türkçe; arayüz metinleri T("...") ile sarılır.
// tools/gen_i18n.cmake derleme sırasında kaynaklardaki T("...") metinlerini toplar (i18n_strings.inc).
// Çeviri: kullanıcı dil seçince Google çeviri (translate.googleapis.com, resmi olmayan uç) Job içinde çağrılır ve
// sonuç <home gameDir>/hybridengine/language/<dil>.bin olarak önbelleğe yazılır; sonraki açılışlarda ağ kullanılmaz.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

class Job;

struct Lang {
    const char* code;
    const char* name;  // kendi dilinde
};
extern const Lang kLangs[];
extern const int  kLangCount;

// Çeviri varsa çevrilmiş metin, yoksa kaynak. "Metin##kimlik" biçiminde yalnızca "##" öncesi çevrilir.
// Dönen işaretçi program boyunca geçerlidir.
const char* T(const char* tr);
std::string Ts(const std::string& tr);  // dinamik metin (tablo dışı olabilir)

std::vector<std::string> i18n_sources();  // derlemede toplanan tüm T("...") metinleri
const std::string&       i18n_lang();
void                     i18n_set(const std::string& lang, std::map<std::string, std::string> table);

fs::path i18n_path(const std::string& homeGameDir, const std::string& lang);
bool     i18n_load(const fs::path& p, std::map<std::string, std::string>& table);
bool     i18n_save(const fs::path& p, const std::map<std::string, std::string>& table);
// table'da olmayan kaynak metinleri çevirir (Job içinde). Biçim belirteçleri (%d, %s ...) bozulan çeviriler atılır.
bool i18n_translate(const std::string& lang, const std::vector<std::string>& src, std::map<std::string, std::string>& table,
                    Job& job, std::string& err);
int i18n_missing(const std::map<std::string, std::string>& table);
// v7.4: gettext .po metnini tabloya ekler (boş, "fuzzy", "#~" ve printf belirteci bozuk girdiler atlanır). Dönüş: eklenen.
int i18n_po_parse(const std::string& text, std::map<std::string, std::string>& table);
// Launcher'a gömülü elle gözden geçirilmiş çeviri (launcher/i18n/<dil>.po). Dönüş: eklenen metin sayısı (yoksa 0).
int i18n_builtin(const std::string& lang, std::map<std::string, std::string>& table);

} // namespace hl
