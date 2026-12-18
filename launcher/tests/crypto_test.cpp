// crypto_test.cpp — bilinen test vektörleri: RFC 8439 2.8.2 (ChaCha20-Poly1305), FIPS 180 SHA-1 "abc",
// RFC 7914 / RFC 6070 benzeri PBKDF2-HMAC-SHA256, vault gidiş-dönüş.
#include "accounts.h"
#include "i18n.h"
#include <map>
#include <cstdio>
#include <cstring>
#include <string>

#include "sha256.h"
#include "vault.h"

static int fails = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++fails;
}

int main() {
    std::uint8_t key[32], nonce[12] = {0x07, 0, 0, 0, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47};
    for (int i = 0; i < 32; ++i) key[i] = std::uint8_t(0x80 + i);
    const std::uint8_t aad[12] = {0x50, 0x51, 0x52, 0x53, 0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7};
    const char* pt = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
                     "sunscreen would be it.";
    const std::size_t n = std::strlen(pt);
    std::uint8_t ct[256], back[256];
    hl::chacha20_poly1305_seal(key, nonce, aad, 12, reinterpret_cast<const std::uint8_t*>(pt), n, ct);
    check(hl::to_hex(ct, 16) == "d31a8d34648e60db7b86afbc53ef7ec2", "chacha20 ciphertext");
    check(hl::to_hex(ct + n, 16) == "1ae10b594f09e26a7e902ecbd0600691", "poly1305 tag");
    check(hl::chacha20_poly1305_open(key, nonce, aad, 12, ct, n + 16, back) && std::memcmp(back, pt, n) == 0, "open");
    ct[3] ^= 1;
    check(!hl::chacha20_poly1305_open(key, nonce, aad, 12, ct, n + 16, back), "tamper rejected");

    hl::Sha1 s;
    s.update("abc", 3);
    check(s.hex() == "a9993e364706816aba3e25717850c26c9cd0d89d", "sha1 abc");
    std::uint8_t dk[32];
    hl::pbkdf2_sha256("password", "salt", 1, dk, 32);
    check(hl::to_hex(dk, 32) == "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b", "pbkdf2 c=1");
    hl::pbkdf2_sha256("password", "salt", 2, dk, 32);
    check(hl::to_hex(dk, 32) == "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43", "pbkdf2 c=2");

    // Oyun içi hesap ekranı (Java PBKDF2WithHmacSHA256, şifre UTF-8) ile aynı sonuç: kPbkdfIter tur, tuz = hex metin.
    hl::pbkdf2_sha256("\xc5\x9f\xc4\xb0" "fre-\xc4\x9f\xc3\xbc\xc3\x87" "1", "0a1b2c3d4e5f", hl::kPbkdfIter, dk, 32);
    check(hl::to_hex(dk, 32) == "1bb31cafbef8202c4cfa7509346fcf7493215a46d62d312e2251183531d51a80", "pbkdf2 java compat");

    std::string blob, plain, err;
    check(hl::vault_seal("gizli veri", blob, err) && hl::vault_open(blob, plain, err) && plain == "gizli veri",
          ("vault roundtrip " + err).c_str());

    // Hesap deposu: JSON gidiş-dönüş, yerel şifre, Microsoft oturumu, şifreli dosya.
    {
        hl::AccountStore st;
        st.deviceFip = "fip_0123456789abcdef";
        st.deviceId = "ppl_x";
        hl::Account o;
        o.id = hl::random_hex(8);
        o.name = "Oyuncu_1";
        o.uuid = hl::offline_uuid(o.name);
        st.list.push_back(o);
        hl::Account m;
        m.id = hl::random_hex(8);
        m.type = hl::AccType::Mail;
        m.name = "Posta";
        m.email = "a@b.co";
        hl::set_password(m, "s3cret-\"q\"");
        st.list.push_back(m);
        hl::Account ms;
        ms.id = "ms1";
        ms.type = hl::AccType::Microsoft;
        ms.name = "Steve";
        ms.uuid = "0123456789abcdef0123456789abcdef";
        ms.mcToken = "tok";
        ms.mcExpires = 1700000000;
        st.list.push_back(ms);
        st.active = m.id;
        hl::AccountStore back;
        std::string e;
        check(hl::accounts_from_json(hl::accounts_to_json(st), back, e) && back.list.size() == 3 && back.active == m.id &&
                  back.deviceFip == st.deviceFip,
              "accounts json roundtrip");
        check(back.list.size() == 3 && back.list[1].type == hl::AccType::Mail && back.list[1].email == "a@b.co" &&
                  back.list[2].mcExpires == 1700000000 && back.list[2].uuid == ms.uuid,
              "accounts fields");
        check(back.list.size() == 3 && hl::check_password(back.list[1], "s3cret-\"q\"") &&
                  !hl::check_password(back.list[1], "s3cret"),
              "local password");
        check(hl::account_auth(back.list[2], "cid").userType == "msa" && hl::account_auth(back.list[0], "").userType == "legacy",
              "account auth type");
        check(hl::valid_email("x.y@z.org") && !hl::valid_email("x@y") && !hl::valid_email("@y.com"), "email check");
        const hl::fs::path f = hl::exe_dir() / "accounts_test.bin";
        hl::AccountStore disk;
        check(hl::accounts_save(f, st, e) && hl::accounts_load(f, disk, e) && disk.list.size() == 3, ("accounts file " + e).c_str());
        std::string raw;
        hl::read_text(f, raw);
        check(raw.find("Posta") == std::string::npos && raw.compare(0, 4, "PPLV") == 0, "accounts file encrypted");
        std::error_code ec;
        hl::fs::remove(f, ec);
    }

    // Dil önbelleği ve T(): "##" kimliği korunur, tablo dışı metin aynen döner.
    {
        std::map<std::string, std::string> t = {{"Kaydet", "Save"}, {"Şifre", "Password"}};
        const hl::fs::path f = hl::exe_dir() / "lang_test.bin";
        std::map<std::string, std::string> back;
        check(hl::i18n_save(f, t) && hl::i18n_load(f, back) && back == t, "language cache roundtrip");
        std::error_code ec;
        hl::fs::remove(f, ec);
        hl::i18n_set("en", t);
        check(std::string(hl::T("Kaydet##ad")) == "Save##ad" && std::string(hl::T("Kaydet")) == "Save" &&
                  std::string(hl::T("Yok")) == "Yok",
              "T() lookup");
        hl::i18n_set("tr", {});
        check(std::string(hl::T("Kaydet")) == "Kaydet", "T() source language");
        check(!hl::i18n_sources().empty(), "i18n source table");
    }

    // v7.4: gömülü elle gözden geçirilmiş İngilizce (launcher/i18n/en.po) her T() metnini kapsar, .po ayrıştırma.
    {
        std::map<std::string, std::string> en;
        const int n = hl::i18n_builtin("en", en);
        int missing = 0;
        for (const auto& s : hl::i18n_sources())
            if (!en.count(s)) ++missing, std::printf("  en.po eksik: %s\n", s.c_str());
        check(n > 0 && missing == 0, "built-in English covers every T() string");
        check(en["Kaydet"] == "Save" && en["%d dünya"] == "%d worlds", "built-in English entries");
        std::map<std::string, std::string> t;
        const char* po = "msgid \"\"\nmsgstr \"Language: xx\\n\"\n\n"
                         "msgid \"Bir\"\nmsgstr \"One\"\n\n"
                         "#, fuzzy\nmsgid \"Iki\"\nmsgstr \"Two\"\n\n"
                         "msgid \"%d dosya\"\nmsgstr \"%s files\"\n\n"
                         "msgid \"Uzun \"\n\"metin \\\"tirnak\\\"\"\nmsgstr \"\"\n\"Long text\"\n\n"
                         "msgid \"Bos\"\nmsgstr \"\"\n\n"
                         "#~ msgid \"Eski\"\n#~ msgstr \"Old\"\n";
        check(hl::i18n_po_parse(po, t) == 2 && t["Bir"] == "One" && t["Uzun metin \"tirnak\""] == "Long text" && !t.count("Iki") &&
                  !t.count("%d dosya") && !t.count("Bos") && !t.count("Eski"),
              ".po parse (fuzzy, bad printf, empty, obsolete skipped)");
        const hl::fs::path f = hl::exe_dir() / "en.bin";
        std::error_code ec;
        hl::fs::remove(f, ec);
        std::map<std::string, std::string> back;
        check(hl::i18n_load(f, back) && back["Kaydet"] == "Save" && !hl::i18n_load(hl::exe_dir() / "xx.bin", back),
              "built-in table without cache file");
        hl::i18n_save(f, {{"Kaydet", "Google Save"}, {"Kod yok", "No code"}});
        check(hl::i18n_load(f, back) && back["Kaydet"] == "Save" && back["Kod yok"] == "No code", "built-in wins over cache");
        hl::fs::remove(f, ec);
    }

    // v7.4 tek tık Microsoft girişi: PKCE (RFC 7636), yetki adresi, geri dönüş isteği ayrıştırma (state/CSRF).
    {
        check(hl::pkce_challenge("dBjftJeZ4CVP-mJ92K9JMfbOrnp0Q1x4z8fnFb8WqAE") == "ilQCYrIRHBWDCP5hbBZMx7MToLKWBpfwR4yvli1CpAY",
              "PKCE S256 challenge (base64url, padding yok)");
        const std::string v1 = hl::pkce_verifier(), v2 = hl::pkce_verifier();
        check(v1.size() == 64 && v1 != v2 && v1.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == std::string::npos,
              "PKCE verifier 64 karakter, rastgele, URL güvenli");
        const std::string u = hl::ms_authorize_url("00000000-0000-0000-0000-000000000001", "http://localhost:51234", "CH", "ST");
        check(u.rfind("https://login.microsoftonline.com/consumers/oauth2/v2.0/authorize?", 0) == 0 &&
                  u.find("redirect_uri=http%3A%2F%2Flocalhost%3A51234") != std::string::npos && u.find("code_challenge_method=S256") != std::string::npos &&
                  u.find("scope=XboxLive.signin%20offline_access") != std::string::npos,
              "Microsoft yetki adresi");
        std::string code, e;
        check(hl::ms_parse_redirect("GET /?code=M.C5_BAY.2%2Bx&state=abc HTTP/1.1", "abc", code, e) && code == "M.C5_BAY.2+x",
              "geri dönüş: kod çözülür");
        check(!hl::ms_parse_redirect("GET /?code=X&state=evil HTTP/1.1", "abc", code, e), "geri dönüş: state tutmazsa reddedilir (CSRF)");
        check(!hl::ms_parse_redirect("GET /?error=access_denied&error_description=User%20cancelled&state=abc HTTP/1.1", "abc", code, e) &&
                  e == "User cancelled",
              "geri dönüş: Microsoft hatası iletilir");
        check(!hl::ms_parse_redirect("POST / HTTP/1.1", "abc", code, e), "geri dönüş: GET dışı reddedilir");
        check(hl::ms_client_id("kendi-id") == "kendi-id", "launcher.json msClientId önceliklidir");
    }

    std::printf("%s\n", fails ? "crypto: HATA" : "crypto: tum testler gecti");
    return fails ? 1 : 0;
}
