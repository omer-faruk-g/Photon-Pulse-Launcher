// secure.cpp — bkz. secure.h
#include "secure.h"

#include <cctype>
#include <cstdio>
#include <cstdint>
#include <cstring>

namespace hl {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool ieq_at(const std::string& s, std::size_t at, const char* word) {
    const std::size_t n = std::strlen(word);
    if (at + n > s.size()) return false;
    for (std::size_t i = 0; i < n; ++i)
        if (std::tolower(static_cast<unsigned char>(s[at + i])) != std::tolower(static_cast<unsigned char>(word[i]))) return false;
    return true;
}

bool word_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

bool windows_device(const std::string& name) {
    const std::string base = lower(name.substr(0, name.find('.')));
    static const char* const fixed[] = {"con", "prn", "aux", "nul", "conin$", "conout$", "clock$"};
    for (const char* d : fixed)
        if (base == d) return true;
    return base.size() == 4 && (base.compare(0, 3, "com") == 0 || base.compare(0, 3, "lpt") == 0) && base[3] >= '0' &&
           base[3] <= '9';
}

bool private_ipv4(const std::string& host) {
    unsigned a0 = 0, b0 = 0, c0 = 0, d0 = 0;
    char tail = 0;
    if (host.empty() || host.find_first_not_of("0123456789.") != std::string::npos ||
        std::sscanf(host.c_str(), "%u.%u.%u.%u%c", &a0, &b0, &c0, &d0, &tail) != 4 || a0 > 255 || b0 > 255 || c0 > 255 || d0 > 255)
        return false;
    const std::uint32_t ip = (a0 << 24) | (b0 << 16) | (c0 << 8) | d0;
    const std::uint32_t a = ip >> 24;
    return a == 10 || a == 127 || (ip & 0xFFF00000u) == 0xAC100000u || (ip & 0xFFFF0000u) == 0xC0A80000u;
}

// Gizli değerin bittiği yer: tırnaklıysa kapanış tırnağı, değilse ayırıcı.
std::size_t value_end(const std::string& s, std::size_t p, char quote) {
    if (quote) {
        while (p < s.size() && s[p] != quote) p += (s[p] == '\\' && p + 1 < s.size()) ? 2 : 1;
        return p;
    }
    while (p < s.size() && !std::isspace(static_cast<unsigned char>(s[p])) && !std::strchr("&,;}]\"'", s[p])) ++p;
    return p;
}

// Adreste olmaması gereken karakterler (boşluk, kontrol, CRLF ile başlık ekleme, tırnak).
bool c_has_bad(const std::string& s) {
    for (unsigned char ch : s)
        if (ch <= 0x20 || ch == 0x7f || ch == '\\' || ch == '"' || ch == '<' || ch == '>' || ch == '`') return true;
    return false;
}

bool token_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || std::strchr("-._~+/=", c); }

} // namespace

bool safe_name(const std::string& n) {
    if (n.empty() || n.size() > 255 || n == "." || n == "..") return false;
    for (unsigned char ch : n)
        if (ch < 0x20 || ch == 0x7f || std::strchr("/\\:*?\"<>|", ch)) return false;
    if (n.back() == '.' || n.back() == ' ' || n.front() == ' ') return false;
    return !windows_device(n);
}

bool safe_rel_path(const std::string& rel) {
    if (rel.empty() || rel.size() > 1024 || rel[0] == '/' || rel[0] == '\\') return false;
    if (rel.size() >= 2 && rel[1] == ':') return false;  // C:... (sürücü göreli dahil)
    std::size_t s = 0;
    for (std::size_t i = 0; i <= rel.size(); ++i) {
        if (i < rel.size() && rel[i] != '/' && rel[i] != '\\') continue;
        if (!safe_name(rel.substr(s, i - s))) return false;  // boş parça ("a//b") da reddedilir
        s = i + 1;
    }
    return true;
}

bool path_within(const fs::path& base, const fs::path& p) {
    std::error_code ec, ec2;
    const fs::path b = fs::weakly_canonical(base, ec), q = fs::weakly_canonical(p, ec2);
    if (ec || ec2 || b.empty()) return false;
    auto bi = b.begin(), qi = q.begin();
    for (; bi != b.end(); ++bi, ++qi) {
        if (bi->empty() && std::next(bi) == b.end()) break;  // sondaki "/" parçası
        if (qi == q.end() || *bi != *qi) return false;
    }
    return true;
}

fs::path safe_join(const fs::path& base, const std::string& rel) {
    if (!safe_rel_path(rel)) return {};
    fs::path out = base;
    std::size_t s = 0;
    for (std::size_t i = 0; i <= rel.size(); ++i)
        if (i == rel.size() || rel[i] == '/' || rel[i] == '\\') out /= fs::u8path(rel.substr(s, i - s)), s = i + 1;
    return path_within(base, out) ? out : fs::path();
}

std::string url_host(const std::string& url) {
    std::size_t p = 0;
    if (url.rfind("https://", 0) == 0) p = 8;
    else if (url.rfind("http://", 0) == 0) p = 7;
    else return "";
    const std::size_t e = url.find_first_of("/?#", p);
    const std::string auth = url.substr(p, e == std::string::npos ? std::string::npos : e - p);
    if (auth.empty() || auth.find('@') != std::string::npos) return "";
    std::string host;
    std::string port;
    if (auth[0] == '[') {
        const std::size_t rb = auth.find(']');
        if (rb == std::string::npos) return "";
        host = auth.substr(0, rb + 1);
        if (rb + 1 < auth.size()) {
            if (auth[rb + 1] != ':') return "";
            port = auth.substr(rb + 2);
        }
    } else {
        const std::size_t c = auth.find(':');
        host = auth.substr(0, c);
        if (c != std::string::npos) port = auth.substr(c + 1);
    }
    if (c_has_bad(host)) return "";
    if (!port.empty() && (port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos)) return "";
    return host.empty() ? "" : lower(host);
}

bool url_allowed(const std::string& url, bool allowLocalHttp) {
    if (url.size() > 8192 || c_has_bad(url)) return false;
    const std::string host = url_host(url);
    if (host.empty()) return false;
    if (url.rfind("https://", 0) == 0) return true;
    return allowLocalHttp && (host == "localhost" || private_ipv4(host));
}

bool host_matches(const std::string& host, const std::string& suffix) {
    const std::string h = lower(host), s = lower(suffix);
    if (h.empty() || s.empty()) return false;
    return h == s || (h.size() > s.size() && h.compare(h.size() - s.size(), s.size(), s) == 0 && h[h.size() - s.size() - 1] == '.');
}

bool jvm_arg_allowed(const std::string& arg) {
    const std::string a = lower(arg);
    static const char* const banned[] = {"-javaagent", "-agentpath", "-agentlib", "-xbootclasspath", "-xrun", "-xdebug",
                                         "-xx:onerror", "-xx:onoutofmemoryerror", "-xx:+startattachlistener",
                                         "-xx:+enabledynamicagentloading", "-djdk.attach.allowattachself",
                                         "-djava.system.class.loader", "-djava.security.manager", "-djava.security.policy",
                                         "--patch-module", "--add-opens=java.base/jdk.internal", "-xx:flightrecorderoptions",
                                         "-xx:startflightrecording", "-xlog:", "-xx:errorfile"};
    for (const char* b : banned)
        if (a.rfind(b, 0) == 0) return false;
    return true;
}

bool pack_quick_cmd_safe(const std::string& cmd, std::string* why) {
    auto no = [&](const std::string& w) { return why && (*why = w, true), false; };
    if (cmd.size() < 2 || cmd[0] != '/') return no("komut / ile başlamalı");
    if (cmd.find("\xC2\xA7") != std::string::npos) return no("§ biçim kodu");
    std::string verb = lower(cmd.substr(1, cmd.find(' ') == std::string::npos ? std::string::npos : cmd.find(' ') - 1));
    if (const std::size_t c = verb.find(':'); c != std::string::npos) verb = verb.substr(c + 1);  // minecraft:op -> op
    for (unsigned char ch : verb)
        if (!std::isalnum(ch) && ch != '_' && ch != '-') return no("komut adı yalnızca harf/rakam olmalı");
    static const char* const banned[] = {
        "op", "deop", "ban", "ban-ip", "banip", "pardon", "pardon-ip", "kick", "stop", "restart", "reload", "rl", "plugman",
        "whitelist", "save-off", "save-all", "difficulty", "gamerule", "execute", "function", "datapack", "data", "fill",
        "clone", "setblock", "summon", "kill", "clear", "give", "item", "enchant", "effect", "attribute", "scoreboard",
        "tag", "team", "trigger", "tellraw", "title", "worldborder", "forceload", "setworldspawn", "spreadplayers",
        "pay", "eco", "economy", "money", "balance-set", "sudo", "lp", "luckperms", "perm", "perms", "pex", "permissions",
        "manuadd", "deluser", "password", "changepassword", "changepass", "unregister", "delhome", "delwarp", "remove",
        "trust", "untrust", "abandonclaim", "abandonallclaims", "transferclaim", "trade", "sell", "sellall", "ah", "auction",
        "transfer", "ignore", "mail", "msg", "tell", "w", "r", "reply", "me", "say", "broadcast", "bc", "pv", "vault",
        "console", "rcon", "sk", "skript", "script", "js", "eval"};
    for (const char* b : banned)
        if (verb == b) return no("pakette izin verilmeyen komut: /" + verb);
    return true;
}

std::string redact_secrets(const std::string& in) {
    std::string s = in;
    // 1) Bearer <jeton>
    for (std::size_t p = 0; (p = lower(s).find("bearer ", p)) != std::string::npos;) {
        std::size_t a = p + 7, e = a;
        while (e < s.size() && token_char(s[e])) ++e;
        if (e > a && s.compare(a, e - a, "***") != 0) s.replace(a, e - a, "***");
        p = a + 3;
    }
    // 2) --accessToken <değer> ve --accessToken=<değer>
    for (std::size_t p = 0; (p = s.find("--accessToken", p)) != std::string::npos;) {
        std::size_t a = p + 13;
        while (a < s.size() && (s[a] == ' ' || s[a] == '=' || s[a] == '\n' || s[a] == '\r' || s[a] == '\t')) ++a;
        const std::size_t e = value_end(s, a, 0);
        if (e > a && s.compare(a, e - a, "***") != 0) s.replace(a, e - a, "***");
        p = a;
    }
    // 3) Bilinen gizli alanlar: "anahtar": "değer", anahtar=değer
    static const char* const keys[] = {"access_token", "refresh_token", "id_token", "accessToken", "refreshToken", "clientToken",
                                       "mcToken", "msRefresh", "mineskinKey", "apiKey", "api_key", "secret", "password",
                                       "device_code", "client_secret"};
    for (const char* k : keys) {
        const std::size_t kl = std::strlen(k);
        for (std::size_t p = 0; p < s.size(); ++p) {
            if (!ieq_at(s, p, k) || (p > 0 && word_char(s[p - 1])) || (p + kl < s.size() && word_char(s[p + kl]))) continue;
            std::size_t a = p + kl;
            if (a < s.size() && (s[a] == '"' || s[a] == '\'')) ++a;
            while (a < s.size() && s[a] == ' ') ++a;
            if (a >= s.size() || (s[a] != ':' && s[a] != '=')) continue;
            ++a;
            while (a < s.size() && s[a] == ' ') ++a;
            char quote = 0;
            if (a < s.size() && (s[a] == '"' || s[a] == '\'')) quote = s[a++];
            const std::size_t e = value_end(s, a, quote);
            if (e > a && s.compare(a, e - a, "***") != 0) s.replace(a, e - a, "***");
            p = a;
        }
    }
    // 4) JWT: eyJ<başlık>.<gövde>.<imza>
    for (std::size_t p = 0; (p = s.find("eyJ", p)) != std::string::npos;) {
        std::size_t e = p, dots = 0;
        while (e < s.size() && (std::isalnum(static_cast<unsigned char>(s[e])) || s[e] == '-' || s[e] == '_' || s[e] == '.'))
            dots += s[e++] == '.';
        if (dots >= 2 && e - p >= 20) {
            s.replace(p, e - p, "eyJ***");
            p += 6;
        } else {
            p = e > p ? e : p + 3;
        }
    }
    return s;
}

} // namespace hl
