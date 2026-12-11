// invite.h — v3.4 18 haneli kriptografik davet kodu.
// Karakter seti [A-Za-z0-9] (62), uzunluk 18: 62^18 ≈ 1,8·10^32 (~107 bit). Rastgelelik random_bytes()
// (Windows BCryptGenRandom, Linux /dev/urandom) ile; modulo sapması olmasın diye 248 ve üstü baytlar atılır.
// Gösterim 6-6-6 tireli ("Ab3xYz-Q9kLmN-7pRsTu"); girişte tire ve boşluklar yok sayılır.
// Sunucuya kodun kendisi değil SHA-256 özeti kaydedilir (invite_hash); kodu yalnızca iki kullanıcı görür.
#pragma once
#include <string>

namespace hl {

constexpr int kInviteLen = 18;

std::string invite_generate();                          // 18 karakter; RNG başarısızsa "" döner
bool        invite_valid(const std::string& code);      // tam 18 karakter, yalnızca [A-Za-z0-9]
std::string invite_format(const std::string& code);     // "AAAAAA-BBBBBB-CCCCCC"
// Yapıştırılan metinden kodu çıkarır: tire, boşluk, satır sonu atılır. Geçersizse false.
bool        invite_parse(const std::string& input, std::string& code);
std::string invite_hash(const std::string& code);       // SHA-256 (küçük harf hex), sunucuya giden değer

// Test için: verilen bayt kaynağından kod üretir (reddetme örneklemesi). src false dönerse "".
std::string invite_generate_from(bool (*src)(unsigned char* out, std::size_t n, void* ctx), void* ctx);

} // namespace hl
