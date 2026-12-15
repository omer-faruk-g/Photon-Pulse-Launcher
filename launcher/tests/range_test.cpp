// range_test.cpp — v7.1 HTTP Range ile kaldığı yerden indirme (yerel mini sunucu, yalnızca 127.0.0.1).
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "net.h"
#include "platform.h"
#include "sha256.h"

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <csignal>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0  // macOS: SIGPIPE aşağıda yok sayılır
#endif
#endif

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

#ifndef _WIN32
// Tek bağlantılık sunucu: rangeOk false ise Range'i yok sayar (200 + tam gövde).
struct Mini {
    int fd = -1, port = 0;
    std::string body, lastRange;
    std::atomic<bool> rangeOk{true};
    std::thread th;
    bool start() {
        fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET, a.sin_addr.s_addr = htonl(INADDR_LOOPBACK), a.sin_port = 0;
        if (bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) || listen(fd, 4)) return false;
        socklen_t l = sizeof(a);
        getsockname(fd, reinterpret_cast<sockaddr*>(&a), &l);
        port = ntohs(a.sin_port);
        th = std::thread([this] { loop(); });
        return true;
    }
    void loop() {
        for (;;) {
            const int c = accept(fd, nullptr, nullptr);
            if (c < 0) return;
            std::string req;
            char buf[2048];
            while (req.find("\r\n\r\n") == std::string::npos) {
                const ssize_t n = recv(c, buf, sizeof(buf), 0);
                if (n <= 0) break;
                req.append(buf, static_cast<std::size_t>(n));
            }
            long long from = -1;
            lastRange.clear();
            for (const char* key : {"Range: bytes=", "range: bytes="}) {
                const auto p = req.find(key);
                if (p != std::string::npos) from = std::atoll(req.c_str() + p + std::strlen(key)), lastRange = std::to_string(from);
            }
            std::string head, out;
            if (from >= 0 && rangeOk) {
                if (from >= static_cast<long long>(body.size())) {
                    head = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\n";
                } else {
                    out = body.substr(static_cast<std::size_t>(from));
                    head = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + std::to_string(from) + "-" +
                           std::to_string(body.size() - 1) + "/" + std::to_string(body.size()) + "\r\n";
                }
            } else {
                out = body, head = "HTTP/1.1 200 OK\r\n";
            }
            head += "Content-Length: " + std::to_string(out.size()) + "\r\nConnection: close\r\n\r\n";
            send(c, head.data(), head.size(), MSG_NOSIGNAL);
            send(c, out.data(), out.size(), MSG_NOSIGNAL);
            close(c);
        }
    }
    void stop() {
        shutdown(fd, SHUT_RDWR);
        close(fd);
        th.join();
    }
};
#endif

int main() {
#ifdef _WIN32
    std::printf("range_test: Windows'ta atlandi (POSIX soket sunucusu)\n");
    return 0;
#else
    std::signal(SIGPIPE, SIG_IGN);
    std::string e;
    if (!net_available(e)) {
        std::printf("range_test: libcurl yok, atlandi (%s)\n", e.c_str());
        return 0;
    }
    Mini m;
    m.body.resize(300000);
    for (std::size_t i = 0; i < m.body.size(); ++i) m.body[i] = static_cast<char>((i * 131 + 7) & 0xFF);
    check(m.start(), "yerel sunucu");
    const std::string url = "http://127.0.0.1:" + std::to_string(m.port) + "/f.bin";
    Sha1 s;
    s.update(m.body.data(), m.body.size());
    const std::string sha = s.hex();
    const fs::path dir = fs::temp_directory_path() / "ppl_range_test", dst = dir / "f.bin", part = dir / "f.bin.part";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    std::string err;

    // 1) .part yok: normal indirme, Range gönderilmez
    check(http_download(url, dst, sha, err) && m.lastRange.empty() && fs::file_size(dst, ec) == m.body.size(), "tam indirme");
    fs::remove(dst, ec);

    // 2) yarım .part: Range ile kalan istenir, SHA-1 tüm dosyaya göre tutar
    write_text(part, m.body.substr(0, 123456));
    err.clear();
    check(http_download(url, dst, sha, err) && m.lastRange == "123456" && fs::file_size(dst, ec) == m.body.size() &&
              !fs::exists(part, ec), ("kaldigi yerden devam (206) " + err).c_str());
    std::string got;
    check(read_text(dst, got) && got == m.body, "devam edilen dosya birebir");
    fs::remove(dst, ec);

    // 3) sunucu Range desteklemiyor: 200 gelir, baştan indirilir
    m.rangeOk = false;
    write_text(part, m.body.substr(0, 1000));
    err.clear();
    check(http_download(url, dst, sha, err) && read_text(dst, got) && got == m.body, "Range yok (200): bastan indirme");
    fs::remove(dst, ec);
    m.rangeOk = true;

    // 4) bozuk .part (yanlış içerik): SHA-1 tutmaz, .part silinir, sonraki deneme temiz
    write_text(part, std::string(5000, 'x'));
    err.clear();
    check(!http_download(url, dst, sha, err) && !fs::exists(part, ec) && !fs::exists(dst, ec), "bozuk .part: SHA-1 reddi + silindi");
    err.clear();
    check(http_download(url, dst, sha, err) && read_text(dst, got) && got == m.body, "sonraki deneme temiz");
    fs::remove(dst, ec);

    // 5) .part dosyası tam boyda: 416 -> baştan
    write_text(part, m.body);
    err.clear();
    check(http_download(url, dst, sha, err) && read_text(dst, got) && got == m.body, "416: bastan indirme");

    m.stop();
    fs::remove_all(dir, ec);
    std::printf("range_test: %s (%d hata)\n", g_fail ? "BASARISIZ" : "tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
#endif
}
