// invite.cpp — bkz. invite.h
#include "invite.h"

#include <cstdint>

#include "sha256.h"
#include "vault.h"

namespace hl {

namespace {

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
constexpr unsigned kLimit = 248;  // 62 * 4: bu değerin altındaki baytlar 62'ye eşit dağılır

bool is_alnum(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

bool system_src(unsigned char* out, std::size_t n, void*) { return random_bytes(out, n); }

} // namespace

std::string invite_generate_from(bool (*src)(unsigned char* out, std::size_t n, void* ctx), void* ctx) {
    std::string code;
    code.reserve(kInviteLen);
    unsigned char buf[32];
    // Her tur 32 bayt; ortalama kabul oranı 248/256, 18 karakter genelde tek turda dolar.
    for (int round = 0; round < 64 && static_cast<int>(code.size()) < kInviteLen; ++round) {
        if (!src(buf, sizeof(buf), ctx)) return "";
        for (unsigned char b : buf) {
            if (b >= kLimit) continue;
            code += kAlphabet[b % 62];
            if (static_cast<int>(code.size()) == kInviteLen) break;
        }
    }
    return static_cast<int>(code.size()) == kInviteLen ? code : "";
}

std::string invite_generate() { return invite_generate_from(system_src, nullptr); }

bool invite_valid(const std::string& code) {
    if (static_cast<int>(code.size()) != kInviteLen) return false;
    for (char c : code)
        if (!is_alnum(c)) return false;
    return true;
}

std::string invite_format(const std::string& code) {
    if (!invite_valid(code)) return code;
    return code.substr(0, 6) + "-" + code.substr(6, 6) + "-" + code.substr(12, 6);
}

bool invite_parse(const std::string& input, std::string& code) {
    std::string c;
    for (char ch : input) {
        if (ch == '-' || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') continue;
        if (!is_alnum(ch)) return false;
        c += ch;
        if (c.size() > static_cast<std::size_t>(kInviteLen)) return false;
    }
    if (!invite_valid(c)) return false;
    code = c;
    return true;
}

std::string invite_hash(const std::string& code) {
    Sha256 h;
    h.update(code.data(), code.size());
    return h.hex();
}

} // namespace hl
