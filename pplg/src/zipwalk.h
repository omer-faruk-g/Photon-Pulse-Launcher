// zipwalk.h — .jar/.zip/.mrpack içini bellekte gezer (merkezi dizin + stored/deflate, iç içe arşivler).
// Zip bombası sınırları: girdi boyutu, toplam açılan bayt, sıkıştırma oranı, girdi sayısı ve iç içe derinlik.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace pplg {

struct ZipLimits {
    std::uint64_t maxEntryBytes = 64ull << 20;   // tek girdi açılmış en çok 64 MB
    std::uint64_t maxTotalBytes = 768ull << 20;  // bir dosya (iç içe dahil) için toplam açılan bayt
    std::uint32_t maxEntries = 50000;
    int           maxDepth = 3;                  // jar içinde jar içinde jar
    double        maxRatio = 250.0;              // 1 MB üstü girdilerde açılmış / sıkıştırılmış
};

enum class ZipStatus { Ok, NotZip, Corrupt, Bomb };
const char* zip_status_name(ZipStatus s);

bool looks_zip(const std::string& data);  // "PK\3\4" ya da boş arşiv imzası

// Her dosya girdisi için fn(iç yol, açılmış veri, derinlik). İç içe arşivler (zip imzalı girdiler) derinlik sınırına
// kadar ayrıca gezilir ve iç yol "a.jar!/META-INF/jars/b.jar!/x.class" biçiminde birleşir.
// Bozuk ya da bomba olan iç arşiv o arşivi atlar ve en kötü durum döndürülür.
using ZipVisitor = std::function<void(const std::string& inner, const std::string& data, int depth)>;
ZipStatus zip_walk(const std::string& data, const ZipLimits& lim, const ZipVisitor& fn);

} // namespace pplg
