// yara_engine.cpp — yara_engine.h. libyara 4.5 (BSD-3-Clause).
#include "yara_engine.h"

#include <cstdint>

#include <yara.h>

#include "pplg_rules.inc"

namespace pplg {
namespace {

void on_compile(int level, const char* file, int line, const YR_RULE*, const char* msg, void* user) {
    auto* err = static_cast<std::string*>(user);
    if (level != YARA_ERROR_LEVEL_ERROR) return;
    if (!err->empty()) *err += "\n";
    *err += std::string(file ? file : "pplg_rules.yar") + ":" + std::to_string(line) + ": " + (msg ? msg : "?");
}

int on_scan(YR_SCAN_CONTEXT*, int message, void* data, void* user) {
    if (message != CALLBACK_MSG_RULE_MATCHING) return CALLBACK_CONTINUE;
    const auto* rule = static_cast<YR_RULE*>(data);
    RuleHit h;
    h.rule = rule->identifier;
    h.level = "suspicious";
    const YR_META* meta;
    yr_rule_metas_foreach(rule, meta) {
        const std::string k = meta->identifier;
        if (meta->type == META_TYPE_INTEGER) {
            if (k == "score") h.score = static_cast<int>(meta->integer);
        } else if (meta->type == META_TYPE_STRING && meta->string) {
            if (k == "level") h.level = meta->string;
            else if (k == "family") h.family = meta->string;
            else if (k == "tr") h.tr = meta->string;
            else if (k == "en") h.en = meta->string;
        }
    }
    static_cast<std::vector<RuleHit>*>(user)->push_back(std::move(h));
    return CALLBACK_CONTINUE;
}

} // namespace

std::string embedded_rules() {
    std::string s(reinterpret_cast<const char*>(kRulesData), kRulesLen);
    for (char& c : s) c = static_cast<char>(static_cast<unsigned char>(c) ^ kRulesKey);
    return s;
}

YaraEngine::~YaraEngine() {
    if (rules_) yr_rules_destroy(rules_);
    if (inited_) yr_finalize();
}

bool YaraEngine::init(std::string& err, const std::string& extraRules) {
    if (yr_initialize() != ERROR_SUCCESS) return err = "libyara baslatilamadi", false;
    inited_ = true;
    YR_COMPILER* c = nullptr;
    if (yr_compiler_create(&c) != ERROR_SUCCESS) return err = "yara derleyicisi olusturulamadi", false;
    yr_compiler_set_callback(c, on_compile, &err);
    yr_compiler_define_boolean_variable(c, "is_entry", 0);
    yr_compiler_define_string_variable(c, "fname", "");
    int bad = yr_compiler_add_string(c, embedded_rules().c_str(), "pplg");
    if (bad == 0 && !extraRules.empty()) bad = yr_compiler_add_string(c, extraRules.c_str(), "ek");
    if (bad == 0 && yr_compiler_get_rules(c, &rules_) != ERROR_SUCCESS) bad = 1, err = "kurallar alinamadi";
    yr_compiler_destroy(c);
    if (bad != 0) return false;
    const YR_RULE* r;
    count_ = 0;
    yr_rules_foreach(rules_, r)++ count_;
    return true;
}

std::vector<RuleHit> YaraEngine::scan(const std::string& data, bool isEntry, const std::string& fname, int timeoutSec,
                                      std::string& err) const {
    std::vector<RuleHit> hits;
    if (!rules_) return err = "kurallar yuklu degil", hits;
    YR_SCANNER* sc = nullptr;
    if (yr_scanner_create(rules_, &sc) != ERROR_SUCCESS) return err = "yara tarayicisi olusturulamadi", hits;
    yr_scanner_define_boolean_variable(sc, "is_entry", isEntry ? 1 : 0);
    yr_scanner_define_string_variable(sc, "fname", fname.c_str());
    yr_scanner_set_flags(sc, SCAN_FLAGS_FAST_MODE);
    yr_scanner_set_timeout(sc, timeoutSec);
    yr_scanner_set_callback(sc, on_scan, &hits);
    const int rc = yr_scanner_scan_mem(sc, reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
    yr_scanner_destroy(sc);
    if (rc == ERROR_SCAN_TIMEOUT) err = "zaman asimi";
    else if (rc != ERROR_SUCCESS) err = "yara hatasi " + std::to_string(rc);
    return hits;
}

} // namespace pplg
