// json.cpp — özyinelemeli iniş ayrıştırıcısı (RFC 8259; \u kaçışları UTF-8'e çevrilir, vekil çiftler dahil).
#include "json.h"

#include <cstdio>
#include <cstdlib>

namespace hl {
namespace {

const Json kNull;

struct Parser {
    const char* p;
    const char* end;
    const char* begin;
    std::string err;

    void ws() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool fail(const char* why) {
        if (err.empty()) err = std::string(why) + " (konum " + std::to_string(p - begin) + ")";
        return false;
    }
    bool lit(const char* w) {
        const char* q = p;
        for (; *w; ++w, ++q)
            if (q >= end || *q != *w) return fail("gecersiz sabit");
        p = q;
        return true;
    }
    static void utf8(std::string& s, unsigned cp) {
        if (cp < 0x80) {
            s += static_cast<char>(cp);
        } else if (cp < 0x800) {
            s += static_cast<char>(0xC0 | (cp >> 6));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            s += static_cast<char>(0xE0 | (cp >> 12));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            s += static_cast<char>(0xF0 | (cp >> 18));
            s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(unsigned& v) {
        if (end - p < 4) return fail("kisa \\u");
        v = 0;
        for (int i = 0; i < 4; ++i, ++p) {
            const char c = *p;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return fail("gecersiz \\u");
        }
        return true;
    }
    bool string(std::string& s) {
        ++p;  // "
        while (p < end && *p != '"') {
            if (*p != '\\') {
                s += *p++;
                continue;
            }
            if (++p >= end) return fail("yarim kacis");
            const char c = *p++;
            switch (c) {
                case '"': s += '"'; break;
                case '\\': s += '\\'; break;
                case '/': s += '/'; break;
                case 'b': s += '\b'; break;
                case 'f': s += '\f'; break;
                case 'n': s += '\n'; break;
                case 'r': s += '\r'; break;
                case 't': s += '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                        p += 2;
                        unsigned lo = 0;
                        if (!hex4(lo)) return false;
                        // v6.2: eşsiz/bozuk vekil U+FFFD olur (taşan kod noktası üretilmez)
                        if (lo >= 0xDC00 && lo < 0xE000) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else {
                            utf8(s, 0xFFFD);
                            cp = lo >= 0xD800 && lo < 0xE000 ? 0xFFFD : lo;
                        }
                    } else if (cp >= 0xD800 && cp < 0xE000) {
                        cp = 0xFFFD;
                    }
                    utf8(s, cp);
                    break;
                }
                default: return fail("bilinmeyen kacis");
            }
        }
        if (p >= end) return fail("kapanmayan metin");
        ++p;
        return true;
    }
    bool value(Json& v, int depth) {
        if (depth > 128) return fail("cok derin");
        ws();
        if (p >= end) return fail("beklenmeyen son");
        switch (*p) {
            case '{': {
                v.type = Json::Obj;
                ++p;
                ws();
                if (p < end && *p == '}') return ++p, true;
                for (;;) {
                    ws();
                    if (p >= end || *p != '"') return fail("anahtar bekleniyor");
                    std::string k;
                    if (!string(k)) return false;
                    ws();
                    if (p >= end || *p != ':') return fail("':' bekleniyor");
                    ++p;
                    if (!value(v.o[k], depth + 1)) return false;
                    ws();
                    if (p < end && *p == ',') { ++p; continue; }
                    if (p < end && *p == '}') return ++p, true;
                    return fail("',' ya da '}' bekleniyor");
                }
            }
            case '[': {
                v.type = Json::Arr;
                ++p;
                ws();
                if (p < end && *p == ']') return ++p, true;
                for (;;) {
                    v.a.emplace_back();
                    if (!value(v.a.back(), depth + 1)) return false;
                    ws();
                    if (p < end && *p == ',') { ++p; continue; }
                    if (p < end && *p == ']') return ++p, true;
                    return fail("',' ya da ']' bekleniyor");
                }
            }
            case '"': v.type = Json::Str; return string(v.s);
            case 't': v.type = Json::Bool; v.b = true; return lit("true");
            case 'f': v.type = Json::Bool; v.b = false; return lit("false");
            case 'n': v.type = Json::Null; return lit("null");
            default: {
                // v6.2: yalnızca JSON sayısı (strtod'un kabul ettiği inf/nan/0x.. reddedilir); büyüklük ±2^53'e kırpılır ki
                // (long long)/(int) dönüşümleri tanımsız davranışa düşmesin.
                if (*p != '-' && (*p < '0' || *p > '9')) return fail("gecersiz deger");
                const char* q = p + (*p == '-');
                if (q >= end || *q < '0' || *q > '9') return fail("gecersiz sayi");
                char* e = nullptr;
                double d = std::strtod(p, &e);
                if (e == p || e > end) return fail("gecersiz deger");
                for (const char* c = p; c < e; ++c)
                    if (*c == 'x' || *c == 'X' || *c == 'n' || *c == 'N' || *c == 'i' || *c == 'I') return fail("gecersiz sayi");
                constexpr double kLim = 9007199254740992.0;
                if (!(d == d)) return fail("gecersiz sayi");
                v.n = d > kLim ? kLim : d < -kLim ? -kLim : d;
                v.type = Json::Num;
                p = e;
                return true;
            }
        }
    }
};

} // namespace

const Json& Json::operator[](const char* k) const {
    if (type != Obj) return kNull;
    auto it = o.find(k);
    return it == o.end() ? kNull : it->second;
}

const Json& Json::operator[](std::size_t i) const {
    return type == Arr && i < a.size() ? a[i] : kNull;
}

bool json_parse(const std::string& text, Json& out, std::string* err) {
    Parser ps{text.data(), text.data() + text.size(), text.data(), {}};
    out = Json{};
    bool ok = ps.value(out, 0);
    if (ok) {
        ps.ws();
        if (ps.p != ps.end) ok = ps.fail("fazla icerik");
    }
    if (!ok && err) *err = ps.err;
    return ok;
}

std::string json_escape(const std::string& s) {
    std::string r;
    r.reserve(s.size() + 2);
    for (unsigned char c : s) {
        switch (c) {
            case '"': r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\n': r += "\\n"; break;
            case '\r': r += "\\r"; break;
            case '\t': r += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    std::snprintf(b, sizeof(b), "\\u%04x", c);
                    r += b;
                } else {
                    r += static_cast<char>(c);
                }
        }
    }
    return r;
}

} // namespace hl
