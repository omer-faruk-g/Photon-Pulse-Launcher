// json.h — küçük JSON okuyucu/yazıcı (ek bağımlılık yok). Yalnızca launcher'da (oyun döngüsü dışı) kullanılır.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace hl {

struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> a;
    std::map<std::string, Json> o;

    const Json& operator[](const char* k) const;  // yoksa Null
    const Json& operator[](std::size_t i) const;   // yoksa Null
    bool has(const char* k) const { return type == Obj && o.count(k) != 0; }
    std::string str(const std::string& def = "") const { return type == Str ? s : def; }
    double num(double def = 0) const { return type == Num ? n : def; }
};

// Hata olursa false; err'e konum + neden yazılır.
bool json_parse(const std::string& text, Json& out, std::string* err = nullptr);
std::string json_escape(const std::string& s);

} // namespace hl
