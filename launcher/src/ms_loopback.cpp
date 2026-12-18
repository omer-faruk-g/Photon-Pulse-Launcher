// ms_loopback.cpp — v7.4 tek tık Microsoft girişi: yerel geri dönüş sunucusu (yalnızca 127.0.0.1, tek bağlantı).
// Akış: rastgele boş bir port dinlenir, varsayılan tarayıcıda Microsoft giriş sayfası açılır, kullanıcı giriş yapınca
// Microsoft tarayıcıyı http://localhost:<port>/?code=...&state=... adresine yönlendirir. Kod PKCE doğrulayıcısıyla
// belirtece çevrilir (gizli anahtar yok, launcher şifreyi hiç görmez), sonra Xbox Live -> Minecraft zinciri.
// Azure kaydında "Mobile and desktop applications" platformuna http://localhost geri dönüş adresi eklenmiş olmalı
// (Microsoft loopback adreslerinde portu yok sayar).
#include "accounts.h"

#include <chrono>
#include <cstring>

#include "job.h"
#include "sockutil.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace hl {
namespace {

#ifdef _WIN32
using raw_sock = SOCKET;
#else
using raw_sock = int;
#endif

void close_raw(raw_sock s) {
#ifdef _WIN32
    closesocket(s);
#else
    ::close(s);
#endif
}

bool readable(raw_sock s, int ms) {
    fd_set f;
    FD_ZERO(&f);
    FD_SET(s, &f);
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    return select(static_cast<int>(s) + 1, &f, nullptr, nullptr, &tv) > 0;
}

void reply(raw_sock c, bool ok, const std::string& msg) {
    const std::string body = std::string("<!doctype html><meta charset=utf-8><title>PPL</title><body style=\"font-family:sans-serif;"
                                         "background:#0d1117;color:#e6edf3;display:flex;align-items:center;justify-content:center;height:90vh\">"
                                         "<div style=\"text-align:center\"><h2>Photon Pulse Launcher</h2><p>") +
                             (ok ? "Giriş tamamlandı. Bu sekmeyi kapatıp launcher'a dönebilirsin.<br>Sign-in complete. You can close this tab."
                                 : "Giriş tamamlanamadı / Sign-in failed: " + msg) +
                             "</p></div></body>";
    const std::string res = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\n"
                            "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    send(c, res.data(), static_cast<int>(res.size()), 0);
}

} // namespace

bool ms_browser_login(const std::string& clientId, Account& a, Job& job, std::string& err) {
    if (clientId.empty()) return err = "Microsoft uygulama kimliği yok", false;
    if (!sock_init()) return err = "ağ başlatılamadı", false;
    raw_sock ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#ifdef _WIN32
    if (ls == INVALID_SOCKET) return err = "yerel dinleyici açılamadı", false;
#else
    if (ls < 0) return err = "yerel dinleyici açılamadı", false;
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // yalnızca bu bilgisayar
    addr.sin_port = 0;                               // boş port
    socklen_t alen = sizeof(addr);
    if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(ls, 4) != 0 ||
        getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &alen) != 0) {
        close_raw(ls);
        return err = "yerel dinleyici açılamadı", false;
    }
    const std::string redirect = "http://localhost:" + std::to_string(ntohs(addr.sin_port));
    const std::string verifier = pkce_verifier(), state = random_hex(16);
    if (verifier.empty()) return close_raw(ls), err = "rastgele sayı üretilemedi", false;
    const std::string url = ms_authorize_url(clientId, redirect, pkce_challenge(verifier), state);
    job.stage("Tarayıcıda Microsoft hesabınla giriş yap");
    if (!open_url(url)) job.log("Tarayıcı açılamadı. Bu adresi tarayıcıya yapıştır: " + url);
    const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    std::string code;
    while (code.empty()) {
        if (job.cancel) return close_raw(ls), err = "İptal edildi", false;
        if (std::chrono::steady_clock::now() > until) return close_raw(ls), err = "5 dakikada giriş yapılmadı, yeniden dene", false;
        if (!readable(ls, 250)) continue;
        raw_sock c = accept(ls, nullptr, nullptr);
#ifdef _WIN32
        if (c == INVALID_SOCKET) continue;
#else
        if (c < 0) continue;
#endif
        std::string head;
        char buf[2048];
        while (head.find("\r\n") == std::string::npos && head.size() < 16384 && readable(c, 3000)) {
            const int n = static_cast<int>(recv(c, buf, sizeof(buf), 0));
            if (n <= 0) break;
            head.append(buf, static_cast<std::size_t>(n));
        }
        const std::string line = head.substr(0, head.find("\r\n"));
        if (line.rfind("GET /favicon", 0) == 0) {  // tarayıcının ek isteği
            close_raw(c);
            continue;
        }
        std::string perr;
        if (ms_parse_redirect(line, state, code, perr)) {
            reply(c, true, "");
        } else {
            reply(c, false, perr);
            close_raw(c);
            if (perr != "beklenmeyen istek") return close_raw(ls), err = "Microsoft: " + perr, false;
            continue;
        }
        close_raw(c);
    }
    close_raw(ls);
    job.stage("Xbox Live ve Minecraft girişi");
    return ms_code_finish(clientId, code, redirect, verifier, a, err);
}

} // namespace hl
