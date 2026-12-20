// handoff.cpp — v7.7 Dünya Devri (bkz. handoff.h, docs/dunya-devri.md).
#include "handoff.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

#include "sha256.h"
#include "sockutil.h"
#include "vault.h"  // random_bytes
#include "worlds.h"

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
bool bad_sock(raw_sock s) { return s == INVALID_SOCKET; }
#else
using raw_sock = int;
bool bad_sock(raw_sock s) { return s < 0; }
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

bool send_all(raw_sock c, const char* p, std::size_t n) {
    while (n > 0) {
        const int k = static_cast<int>(send(c, p, static_cast<int>(std::min<std::size_t>(n, 1 << 20)), 0));
        if (k <= 0) return false;
        p += k, n -= static_cast<std::size_t>(k);
    }
    return true;
}

void respond(raw_sock c, int code, const std::string& reason, const std::string& body, const std::string& extra = "") {
    const std::string h = "HTTP/1.1 " + std::to_string(code) + " " + reason +
                          "\r\nContent-Type: application/json; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\n" + extra +
                          "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
    send_all(c, h.data(), h.size()) && send_all(c, body.data(), body.size());
}

constexpr const char* kAlpha = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";  // I, O, 0, 1 yok: elle yazarken karışmasın

std::string pct_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += static_cast<char>(c);
        else o += '%', o += hex[c >> 4], o += hex[c & 15];
    }
    return o;
}

std::string pct_decode(const std::string& s, bool& ok) {
    std::string o;
    ok = true;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            auto hv = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
            const int a = hv(s[i + 1]), b = hv(s[i + 2]);
            if (a < 0 || b < 0) return ok = false, "";
            o += static_cast<char>(a * 16 + b);
            i += 2;
        } else if (s[i] == '%') {
            return ok = false, "";
        } else {
            o += s[i] == '+' ? ' ' : s[i];
        }
    }
    return o;
}

std::string query_param(const std::string& q, const std::string& key) {
    std::size_t i = 0;
    while (i <= q.size()) {
        const std::size_t amp = q.find('&', i), end = amp == std::string::npos ? q.size() : amp;
        const std::string kv = q.substr(i, end - i);
        const std::size_t eq = kv.find('=');
        if (eq != std::string::npos && kv.substr(0, eq) == key) {
            bool ok = false;
            std::string v = pct_decode(kv.substr(eq + 1), ok);
            return ok ? v : "";
        }
        if (amp == std::string::npos) break;
        i = amp + 1;
    }
    return "";
}

std::string json_str(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += static_cast<char>(c);
        else if (c < 0x20) {
            char b[8];
            std::snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        } else o += static_cast<char>(c);
    }
    return o + "\"";
}

std::string lower_ascii(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool is_hex64(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

}  // namespace

std::string handoff_new_token() {
    std::uint8_t b[26];
    if (!random_bytes(b, sizeof(b))) return "";
    std::string t;
    for (std::uint8_t x : b) t += kAlpha[x & 31];  // 32 = 2^5: modulo sapması yok
    return t;
}

bool handoff_token_eq(const std::string& a, const std::string& b) {
    if (a.size() != b.size() || a.empty()) return false;
    unsigned d = 0;
    for (std::size_t i = 0; i < a.size(); ++i) d |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    return d == 0;
}

std::string handoff_pretty_token(const std::string& t) {
    std::string o;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (i && i % 4 == 0) o += '-';
        o += t[i];
    }
    return o;
}

std::string handoff_url(const HandoffOffer& o) {
    std::string u = "ppl://devir?m=" + o.mode + "&h=" + o.host + "&p=" + std::to_string(o.port) + "&t=" + o.token;
    if (!o.version.empty()) u += "&v=" + pct_encode(o.version);
    if (!o.name.empty()) u += "&n=" + pct_encode(o.name);
    return u;
}

bool handoff_parse_url(const std::string& url, HandoffOffer& o) {
    const std::string pre = "ppl://devir?";
    if (url.rfind(pre, 0) != 0 || url.size() > 2048) return false;
    const std::string q = url.substr(pre.size());
    bool wellFormed = false;
    pct_decode(q, wellFormed);  // bozuk %-kodlaması olan adres hiç kabul edilmez
    if (!wellFormed) return false;
    HandoffOffer r;
    r.mode = query_param(q, "m");
    r.host = query_param(q, "h");
    r.token = query_param(q, "t");
    r.version = query_param(q, "v");
    r.name = query_param(q, "n");
    const std::string p = query_param(q, "p");
    std::uint32_t ip = 0;
    if (r.mode != "send" && r.mode != "receive") return false;
    if (!ipv4_parse(r.host, ip) || !ipv4_not_public(ip)) return false;  // yalnızca yerel ağ adresi
    if (p.empty() || p.size() > 5 || p.find_first_not_of("0123456789") != std::string::npos) return false;
    r.port = std::stoi(p);
    if (r.port < 1024 || r.port > 65535) return false;
    if (r.token.size() != 26 || r.token.find_first_not_of(kAlpha) != std::string::npos) return false;
    if (r.name.size() > 128 || r.version.size() > 32) return false;
    o = r;
    return true;
}

bool handoff_import(const fs::path& zip, const fs::path& savesDir, const fs::path& backupDir, std::string& folder,
                    std::string& replaced, std::string& err) {
    std::error_code ec;
    fs::create_directories(savesDir, ec);
    std::string got;
    if (!world_restore(zip, savesDir, got, err)) return false;
    folder = got;
    replaced.clear();
    // Gelen dünyanın adı (level.dat) ve zip kök klasörü.
    const fs::path gameDir = savesDir.parent_path();
    WorldInfo incoming;
    std::vector<WorldInfo> all = worlds_list(gameDir, false);
    for (const WorldInfo& w : all)
        if (w.folder == got) incoming = w;
    // Aynı dünyanın eski kopyası: önce kök klasör adı (" (2)" eki olmadan), yoksa aynı LevelName.
    std::string base = got;
    if (const std::size_t sp = base.rfind(" ("); sp != std::string::npos && !base.empty() && base.back() == ')') base = base.substr(0, sp);
    const WorldInfo* old = nullptr;
    for (const WorldInfo& w : all)
        if (w.folder != got && w.folder == base) old = &w;
    if (!old)
        for (const WorldInfo& w : all)
            if (w.folder != got && !incoming.name.empty() && w.name == incoming.name) old = &w;
    if (!old) return true;  // yeni dünya: olduğu gibi kalır
    fs::path backup, trashed;
    if (!world_backup(*old, backupDir, "devir-oncesi", backup, err)) return err = "eski kopya yedeklenemedi: " + err, false;
    if (!world_trash(gameDir, *old, trashed, err)) return err = "eski kopya taşınamadı: " + err, false;
    fs::rename(savesDir / P(got), savesDir / P(old->folder), ec);
    if (ec) return err = "yeni dünya yerine konamadı: " + ec.message(), false;
    folder = old->folder;
    replaced = U(backup);
    return true;
}

bool HandoffServer::start(HandoffOffer& offer, const fs::path& zip, const fs::path& savesDir, const fs::path& backupDir,
                          const fs::path& tempDir, std::string& err, bool bindAny, int ttlSeconds) {
    stop();
    if (offer.mode != "send" && offer.mode != "receive") return err = "geçersiz mod", false;
    if (!sock_init()) return err = "ağ başlatılamadı", false;
    offer.token = handoff_new_token();
    if (offer.token.empty()) return err = "rastgele sayı üretilemedi", false;
    raw_sock ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (bad_sock(ls)) return err = "dinleyici açılamadı", false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(bindAny ? INADDR_ANY : INADDR_LOOPBACK);
    addr.sin_port = 0;
    socklen_t alen = sizeof(addr);
    if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(ls, 4) != 0 ||
        getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &alen) != 0) {
        close_raw(ls);
        return err = "dinleyici açılamadı", false;
    }
    offer.port = ntohs(addr.sin_port);
    if (offer.mode == "send") {
        std::error_code ec;
        offer.bytes = static_cast<long long>(fs::file_size(zip, ec));
        if (ec) return close_raw(ls), err = "zip okunamadı", false;
        offer.sha256 = sha256_file(zip);
    }
    auto sh = std::make_shared<Shared>();
    sh->run = true;
    sh->st.state = State::Waiting;
    sh->st.total = offer.bytes;
    st_ = sh;
    const HandoffOffer o = offer;
    th_ = std::thread([sh, o, ls, zip, savesDir, backupDir, tempDir, ttlSeconds]() {
        auto set = [&](State s, const std::string& msg) {
            std::lock_guard<std::mutex> l(sh->m);
            sh->st.state = s;
            sh->st.message = msg;
        };
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(ttlSeconds);
        int badTokens = 0;
        while (sh->run) {
            if (std::chrono::steady_clock::now() > until) {
                set(State::Expired, "süre doldu");
                break;
            }
            if (!readable(ls, 250)) continue;
            raw_sock c = accept(ls, nullptr, nullptr);
            if (bad_sock(c)) continue;
            // İstek satırı + başlıklar (en çok 16 KB, 5 sn).
            std::string head;
            char buf[8192];
            while (head.find("\r\n\r\n") == std::string::npos && head.size() < 16384 && readable(c, 5000)) {
                const int n = static_cast<int>(recv(c, buf, sizeof(buf), 0));
                if (n <= 0) break;
                head.append(buf, static_cast<std::size_t>(n));
            }
            const std::size_t hend = head.find("\r\n\r\n");
            if (hend == std::string::npos) {
                close_raw(c);
                continue;
            }
            std::string rest = head.substr(hend + 4);
            const std::string line = head.substr(0, head.find("\r\n"));
            const std::size_t sp1 = line.find(' '), sp2 = line.find(' ', sp1 + 1);
            const std::string method = line.substr(0, sp1), target = sp1 == std::string::npos ? "" : line.substr(sp1 + 1, sp2 - sp1 - 1);
            const std::string path = target.substr(0, target.find('?')),
                              query = target.find('?') == std::string::npos ? "" : target.substr(target.find('?') + 1);
            auto header = [&](const std::string& key) {
                const std::string low = lower_ascii(head.substr(0, hend)), k = "\r\n" + lower_ascii(key) + ":";
                const std::size_t p = low.find(k);
                if (p == std::string::npos) return std::string();
                std::size_t s = p + k.size(), e = head.find("\r\n", s);
                std::string v = head.substr(s, (e == std::string::npos || e > hend ? hend : e) - s);
                while (!v.empty() && v.front() == ' ') v.erase(v.begin());
                while (!v.empty() && (v.back() == ' ' || v.back() == '\r')) v.pop_back();
                return v;
            };
            std::string tok = header("X-PPL-Token");
            if (tok.empty()) tok = query_param(query, "t");
            if (!handoff_token_eq(tok, o.token)) {
                respond(c, 403, "Forbidden", "{\"ok\":false,\"error\":\"kod yanlis\"}");
                close_raw(c);
                if (++badTokens >= 10) {
                    set(State::Failed, "10 yanlış kod denemesi: devir kapatıldı");
                    break;
                }
                continue;
            }
            if (method == "GET" && path == "/ppl/devir/info") {
                respond(c, 200, "OK",
                        "{\"ok\":true,\"proto\":1,\"mode\":" + json_str(o.mode) + ",\"name\":" + json_str(o.name) + ",\"version\":" +
                            json_str(o.version) + ",\"bytes\":" + std::to_string(o.bytes) + ",\"sha256\":" + json_str(o.sha256) + "}");
                close_raw(c);
                continue;
            }
            if (o.mode == "send" && method == "GET" && path == "/ppl/devir/world.zip") {
                std::ifstream in(zip, std::ios::binary);
                if (!in) {
                    respond(c, 500, "Error", "{\"ok\":false,\"error\":\"zip okunamadi\"}");
                    close_raw(c);
                    continue;
                }
                set(State::Transferring, "");
                const std::string h = "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nCache-Control: no-store\r\nConnection: close\r\n"
                                      "X-PPL-Sha256: " + o.sha256 + "\r\nContent-Length: " + std::to_string(o.bytes) + "\r\n\r\n";
                bool ok = send_all(c, h.data(), h.size());
                std::vector<char> b(1 << 16);
                long long sent = 0;
                while (ok && sh->run && in) {
                    in.read(b.data(), static_cast<std::streamsize>(b.size()));
                    const std::streamsize n = in.gcount();
                    if (n <= 0) break;
                    ok = send_all(c, b.data(), static_cast<std::size_t>(n));
                    sent += n;
                    std::lock_guard<std::mutex> l(sh->m);
                    sh->st.done = sent;
                }
                close_raw(c);
                if (ok && sent == o.bytes) {
                    set(State::Done, "telefona gönderildi");
                    break;
                }
                set(State::Waiting, "aktarım yarıda kaldı, telefon yeniden deneyebilir");
                continue;
            }
            if (o.mode == "receive" && method == "PUT" && path == "/ppl/devir/world.zip") {
                const std::string clen = header("Content-Length"), want = lower_ascii(header("X-PPL-Sha256"));
                const long long total = clen.empty() || clen.size() > 12 || clen.find_first_not_of("0123456789") != std::string::npos
                                            ? -1 : std::stoll(clen);
                if (total <= 0 || total > 3900ll * 1024 * 1024 || !is_hex64(want)) {
                    respond(c, 400, "Bad Request", "{\"ok\":false,\"error\":\"boyut ya da ozet gecersiz\"}");
                    close_raw(c);
                    continue;
                }
                {
                    std::lock_guard<std::mutex> l(sh->m);
                    sh->st.state = State::Transferring;
                    sh->st.total = total;
                    sh->st.done = 0;
                }
                std::error_code ec;
                fs::create_directories(tempDir, ec);
                const fs::path tmp = tempDir / ("devir-" + o.token.substr(0, 8) + ".zip");
                Sha256 sha;
                long long got = 0;
                bool ok = true;
                {
                    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                    ok = static_cast<bool>(out);
                    if (!rest.empty()) {
                        const std::size_t k = static_cast<std::size_t>(std::min<long long>(total, static_cast<long long>(rest.size())));
                        out.write(rest.data(), static_cast<std::streamsize>(k));
                        sha.update(rest.data(), k);
                        got += static_cast<long long>(k);
                    }
                    std::vector<char> b(1 << 16);
                    while (ok && sh->run && got < total && readable(c, 30000)) {
                        const int n = static_cast<int>(recv(c, b.data(), static_cast<int>(std::min<long long>(total - got, static_cast<long long>(b.size()))), 0));
                        if (n <= 0) break;
                        out.write(b.data(), n);
                        sha.update(b.data(), static_cast<std::size_t>(n));
                        got += n;
                        std::lock_guard<std::mutex> l(sh->m);
                        sh->st.done = got;
                    }
                    ok = ok && static_cast<bool>(out);
                }
                if (!ok || got != total || sha.hex() != want) {
                    fs::remove(tmp, ec);
                    respond(c, 400, "Bad Request", "{\"ok\":false,\"error\":\"aktarim eksik ya da ozet tutmuyor\"}");
                    close_raw(c);
                    set(State::Waiting, "aktarım bozuk geldi, telefon yeniden deneyebilir");
                    continue;
                }
                std::string folder, replaced, ierr;
                const bool imported = handoff_import(tmp, savesDir, backupDir, folder, replaced, ierr);
                fs::remove(tmp, ec);
                if (!imported) {
                    respond(c, 422, "Unprocessable", "{\"ok\":false,\"error\":" + json_str(ierr) + "}");
                    close_raw(c);
                    set(State::Failed, ierr);
                    break;
                }
                respond(c, 200, "OK", "{\"ok\":true,\"folder\":" + json_str(folder) + "}");
                close_raw(c);
                set(State::Done, folder + (replaced.empty() ? "" : "\n" + replaced));
                break;
            }
            respond(c, 404, "Not Found", "{\"ok\":false}");
            close_raw(c);
        }
        close_raw(ls);
        sh->run = false;
    });
    return true;
}

void HandoffServer::stop() {
    if (st_) st_->run = false;
    if (th_.joinable()) th_.join();
}

HandoffServer::Status HandoffServer::status() const {
    if (!st_) return {};
    std::lock_guard<std::mutex> l(st_->m);
    return st_->st;
}

}  // namespace hl
