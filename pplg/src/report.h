// report.h — pplg çıktısı: satır başına bir JSON nesnesi (launcher okur). Küçük, bağımlılıksız yazıcı.
#pragma once
#include <string>

namespace pplg {

std::string json_str(const std::string& s);  // tırnaklı + kaçışlı; geçersiz UTF-8 baytları U+FFFD olur

class JObj {
public:
    JObj& str(const char* k, const std::string& v);
    JObj& num(const char* k, double v);
    JObj& integer(const char* k, long long v);
    JObj& boolean(const char* k, bool v);
    JObj& raw(const char* k, const std::string& json);  // hazır JSON (dizi/nesne)
    std::string done() const { return s_ + "}"; }

private:
    void key(const char* k);
    std::string s_ = "{";
    bool first_ = true;
};

} // namespace pplg
