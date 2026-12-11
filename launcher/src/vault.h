// vault.h — şifreli .bin dosyaları (accounts.bin).
// Windows: DPAPI (CryptProtectData) — dosya yalnızca aynı Windows kullanıcısında açılır.
// Linux: ChaCha20-Poly1305 (RFC 8439); 32 baytlık anahtar ~/.config/photonpulse/vault.key (0600).
// Biçim: "PPLV" + sürüm baytı (1) + yük. Bu dosya launcher dışında native motorda da derlenir (oyun içi hesap ekranı):
// platform.h'ye ve launcher'ın diğer dosyalarına bağımlı değildir.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace hl {

bool vault_seal(const std::string& plain, std::string& blob, std::string& err);
bool vault_open(const std::string& blob, std::string& plain, std::string& err);

bool vault_write_file(const std::filesystem::path& p, const std::string& plain, std::string& err);
// Dosya yoksa plain boş + true (ilk çalıştırma).
bool vault_read_file(const std::filesystem::path& p, std::string& plain, std::string& err);

bool random_bytes(std::uint8_t* out, std::size_t n);

// RFC 8439 AEAD (test ve Linux yolu için dışarı açık). out = şifreli metin + 16 bayt etiket.
void chacha20_poly1305_seal(const std::uint8_t key[32], const std::uint8_t nonce[12], const std::uint8_t* aad,
                            std::size_t aadLen, const std::uint8_t* in, std::size_t n, std::uint8_t* out);
// Etiket doğrulanamazsa false (out değişmiş olabilir; kullanılmamalı).
bool chacha20_poly1305_open(const std::uint8_t key[32], const std::uint8_t nonce[12], const std::uint8_t* aad,
                            std::size_t aadLen, const std::uint8_t* in, std::size_t n, std::uint8_t* out);

} // namespace hl
