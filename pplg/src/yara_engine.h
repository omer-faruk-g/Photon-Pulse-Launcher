// yara_engine.h — libyara sarmalayıcısı: gömülü pplg_rules.yar'ı bir kez derler, bellekteki veriyi tarar.
#pragma once
#include <string>
#include <vector>

struct YR_RULES;

namespace pplg {

// Bir kuralın eşleşmesi. Seviye kuralın meta alanından gelir:
//   malware    — tek başına zararlı kanıtı (ör. Fractureiser izi, Discord token + webhook birlikte)
//   suspicious — meşru modlarda da görülebilir; puanı (score) toplanır, eşik aşılırsa dosya şüpheli sayılır
struct RuleHit {
    std::string rule, level, family, tr, en;
    int         score = 0;
};

class YaraEngine {
public:
    YaraEngine() = default;
    ~YaraEngine();
    YaraEngine(const YaraEngine&) = delete;
    YaraEngine& operator=(const YaraEngine&) = delete;

    // Gömülü kurallar + (varsa) extraRules metni. Hata metni err'e.
    bool init(std::string& err, const std::string& extraRules = "");
    int  rule_count() const { return count_; }
    // Veriyi tarar; isEntry/fname kuralların dış değişkenleri (arşiv girdisi mi, küçük harf ad). Zaman aşımı saniye.
    std::vector<RuleHit> scan(const std::string& data, bool isEntry, const std::string& fname, int timeoutSec,
                              std::string& err) const;

private:
    YR_RULES* rules_ = nullptr;
    int       count_ = 0;
    bool      inited_ = false;
};

// Gömülü kural metni (test ve "pplg rules" için).
std::string embedded_rules();

} // namespace pplg
