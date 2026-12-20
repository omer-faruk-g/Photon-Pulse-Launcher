// wsclient.cpp — bkz. wsclient.h
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif
#include "wsclient.h"

#include <atomic>
#include <cstring>
#include <mutex>

#include "sha256.h"
#include "vault.h"  // random_bytes

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#else
#include <dlfcn.h>
#include <poll.h>
#endif

namespace hl {

// ============================================================ çerçeveleme
namespace ws {

std::string encode(Op op, const void* p, std::size_t n, const std::uint8_t mask[4]) {
    std::string f;
    f.reserve(n + 14);
    f.push_back(static_cast<char>(0x80 | op));
    if (n < 126) {
        f.push_back(static_cast<char>(0x80 | n));
    } else if (n <= 0xFFFF) {
        f.push_back(static_cast<char>(0x80 | 126));
        f.push_back(static_cast<char>(n >> 8));
        f.push_back(static_cast<char>(n & 0xFF));
    } else {
        f.push_back(static_cast<char>(0x80 | 127));
        for (int i = 7; i >= 0; --i) f.push_back(static_cast<char>((static_cast<std::uint64_t>(n) >> (i * 8)) & 0xFF));
    }
    f.append(reinterpret_cast<const char*>(mask), 4);
    const std::size_t at = f.size();
    f.append(static_cast<const char*>(p), n);
    for (std::size_t i = 0; i < n; ++i) f[at + i] = static_cast<char>(f[at + i] ^ mask[i & 3]);
    return f;
}

Parser::Result Parser::next(Op& op, std::string& payload, std::string& err) {
    for (;;) {
        if (buf_.size() < 2) return kNeedMore;
        const auto b0 = static_cast<std::uint8_t>(buf_[0]), b1 = static_cast<std::uint8_t>(buf_[1]);
        const bool fin = b0 & 0x80;
        const Op   o = static_cast<Op>(b0 & 0x0F);
        if (b0 & 0x70) return err = "ws: RSV biti", kError;
        if (b1 & 0x80) return err = "ws: sunucu çerçevesi maskeli", kError;
        std::uint64_t len = b1 & 0x7F;
        std::size_t   hdr = 2;
        if (len == 126) {
            if (buf_.size() < 4) return kNeedMore;
            len = (static_cast<std::uint8_t>(buf_[2]) << 8) | static_cast<std::uint8_t>(buf_[3]);
            hdr = 4;
        } else if (len == 127) {
            if (buf_.size() < 10) return kNeedMore;
            len = 0;
            for (int i = 0; i < 8; ++i) len = (len << 8) | static_cast<std::uint8_t>(buf_[2 + i]);
            hdr = 10;
        }
        const bool control = o >= kClose;
        if (control && (len > 125 || !fin)) return err = "ws: geçersiz denetim çerçevesi", kError;
        if (len > kMaxMessage || frag_.size() + len > kMaxMessage) return err = "ws: ileti çok büyük", kError;
        if (buf_.size() < hdr + len) return kNeedMore;
        std::string data = buf_.substr(hdr, static_cast<std::size_t>(len));
        buf_.erase(0, hdr + static_cast<std::size_t>(len));
        if (control) {
            op = o;
            payload = std::move(data);
            return kMessage;
        }
        if (o == kCont) {
            if (!inFrag_) return err = "ws: beklenmeyen devam çerçevesi", kError;
            frag_ += data;
        } else if (o == kText || o == kBinary) {
            if (inFrag_) return err = "ws: parçalı ileti yarıda kaldı", kError;
            fragOp_ = o;
            frag_ = std::move(data);
            inFrag_ = true;
        } else {
            return err = "ws: bilinmeyen işlem kodu", kError;
        }
        if (fin) {
            inFrag_ = false;
            op = fragOp_;
            payload = std::move(frag_);
            frag_.clear();
            return kMessage;
        }
    }
}

std::string base64(const std::uint8_t* p, std::size_t n) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    for (std::size_t i = 0; i < n; i += 3) {
        const std::uint32_t v = (p[i] << 16) | ((i + 1 < n ? p[i + 1] : 0) << 8) | (i + 2 < n ? p[i + 2] : 0);
        o.push_back(t[(v >> 18) & 63]);
        o.push_back(t[(v >> 12) & 63]);
        o.push_back(i + 1 < n ? t[(v >> 6) & 63] : '=');
        o.push_back(i + 2 < n ? t[v & 63] : '=');
    }
    return o;
}

std::string accept_key(const std::string& secKey) {
    Sha1 s;
    const std::string in = secKey + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    s.update(in.data(), in.size());
    const std::string hx = s.hex();
    std::uint8_t raw[20];
    for (int i = 0; i < 20; ++i) raw[i] = static_cast<std::uint8_t>(std::stoi(hx.substr(i * 2, 2), nullptr, 16));
    return base64(raw, 20);
}

} // namespace ws

namespace {

struct Url {
    bool        secure = false;
    std::string host, path;
    int         port = 0;
};

bool parse_ws_url(const std::string& u, Url& o, std::string& err) {
    std::string rest;
    if (u.rfind("wss://", 0) == 0) o.secure = true, rest = u.substr(6);
    else if (u.rfind("ws://", 0) == 0) rest = u.substr(5);
    else return err = "adres ws:// ya da wss:// ile başlamalı", false;
    const std::size_t sl = rest.find('/');
    std::string hp = sl == std::string::npos ? rest : rest.substr(0, sl);
    o.path = sl == std::string::npos ? "/" : rest.substr(sl);
    const std::size_t c = hp.rfind(':');
    o.port = o.secure ? 443 : 80;
    if (c != std::string::npos) {
        try {
            o.port = std::stoi(hp.substr(c + 1));
        } catch (...) {
            return err = "geçersiz port", false;
        }
        hp = hp.substr(0, c);
    }
    o.host = hp;
    if (o.host.empty() || o.host.find_first_of(" \r\n@") != std::string::npos) return err = "geçersiz adres", false;
    // Düz ws:// yalnızca bu bilgisayar ve yerel ağ için (testler, kendi barındırdığın röle).
    if (!o.secure && !(o.host == "localhost" || o.host.rfind("127.", 0) == 0 || o.host.rfind("10.", 0) == 0 ||
                       o.host.rfind("192.168.", 0) == 0))
        return err = "şifresiz ws:// yalnızca yerel ağda kullanılabilir", false;
    return true;
}

#ifndef _WIN32
std::string mask_key() {
    std::uint8_t m[4] = {0x5a, 0x1c, 0x93, 0x07};
    random_bytes(m, 4);
    return std::string(reinterpret_cast<char*>(m), 4);
}
#endif

} // namespace

#ifdef _WIN32
// ============================================================ Windows (WinHTTP)
namespace {
std::wstring W(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
} // namespace

struct WsClient::Impl {
    HINTERNET          session = nullptr, conn = nullptr;
    std::atomic<HINTERNET> sock{nullptr};
    std::mutex         sendM;
    std::atomic<bool>  closing{false};

    void shut() {
        HINTERNET s = sock.exchange(nullptr);
        if (s) {
            WinHttpWebSocketShutdown(s, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
            WinHttpCloseHandle(s);  // bekleyen WinHttpWebSocketReceive'i iptal eder
        }
    }
    ~Impl() {
        shut();
        if (conn) WinHttpCloseHandle(conn);
        if (session) WinHttpCloseHandle(session);
    }
};

WsClient::WsClient() : d_(new Impl) {}
WsClient::~WsClient() = default;
bool WsClient::open() const { return d_->sock.load() != nullptr && !d_->closing; }

bool WsClient::connect(const std::string& url, std::string& err, int* httpStatus, int timeoutMs) {
    if (httpStatus) *httpStatus = 0;
    Url u;
    if (!parse_ws_url(url, u, err)) return false;
    d_->session = WinHttpOpen(L"PhotonPulseLauncher/7.8", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    if (!d_->session) return err = "WinHttpOpen başarısız", false;
    WinHttpSetTimeouts(d_->session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
    d_->conn = WinHttpConnect(d_->session, W(u.host).c_str(), static_cast<INTERNET_PORT>(u.port), 0);
    if (!d_->conn) return err = "röleye bağlanılamadı", false;
    HINTERNET r = WinHttpOpenRequest(d_->conn, L"GET", W(u.path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, u.secure ? WINHTTP_FLAG_SECURE : 0);
    if (!r) return err = "WinHttpOpenRequest başarısız", false;
    bool ok = WinHttpSetOption(r, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) &&
              WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(r, nullptr);
    if (!ok) {
        err = "röleye bağlanılamadı (hata " + std::to_string(GetLastError()) + ")";
        WinHttpCloseHandle(r);
        return false;
    }
    DWORD status = 0, sz = sizeof(status);
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status,
                        &sz, WINHTTP_NO_HEADER_INDEX);
    if (status != 101) {
        if (httpStatus) *httpStatus = static_cast<int>(status);
        err = "röle isteği reddetti (HTTP " + std::to_string(status) + ")";
        WinHttpCloseHandle(r);
        return false;
    }
    HINTERNET s = WinHttpWebSocketCompleteUpgrade(r, 0);
    WinHttpCloseHandle(r);
    if (!s) return err = "WebSocket yükseltmesi başarısız", false;
    // Uzun oturum: veri gelmese de bağlantı açık kalır (WinHTTP 30 sn'de bir kendisi ping atar).
    DWORD zero = 0;
    WinHttpSetOption(s, WINHTTP_OPTION_RECEIVE_TIMEOUT, &zero, sizeof(zero));
    d_->sock = s;
    return true;
}

bool WsClient::send_binary(const void* p, std::size_t n) {
    std::lock_guard<std::mutex> l(d_->sendM);
    HINTERNET s = d_->sock.load();
    if (!s || d_->closing) return false;
    return WinHttpWebSocketSend(s, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE, const_cast<void*>(p),
                                static_cast<DWORD>(n)) == NO_ERROR;
}

bool WsClient::send_text(const std::string& t) {
    std::lock_guard<std::mutex> l(d_->sendM);
    HINTERNET s = d_->sock.load();
    if (!s || d_->closing) return false;
    return WinHttpWebSocketSend(s, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, const_cast<char*>(t.data()),
                                static_cast<DWORD>(t.size())) == NO_ERROR;
}

WsClient::Rx WsClient::recv(std::string& out) {
    out.clear();
    char buf[65536];
    for (;;) {
        HINTERNET s = d_->sock.load();
        if (!s || d_->closing) return Rx::Closed;
        DWORD got = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
        const DWORD rc = WinHttpWebSocketReceive(s, buf, sizeof(buf), &got, &type);
        if (rc == ERROR_WINHTTP_TIMEOUT && !d_->closing) continue;
        if (rc != NO_ERROR) return Rx::Closed;
        if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) return Rx::Closed;
        if (out.size() + got > ws::kMaxMessage) return Rx::Closed;
        out.append(buf, got);
        if (type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) return Rx::Binary;
        if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) return Rx::Text;
        // *_FRAGMENT_BUFFER_TYPE: devamı gelecek
    }
}

void WsClient::close() {
    d_->closing = true;
    std::lock_guard<std::mutex> l(d_->sendM);
    d_->shut();
}

#else
// ============================================================ Linux / macOS (libcurl CONNECT_ONLY)
namespace {
struct CurlWs {
    using init_t = void* (*)();
    using setopt_t = int (*)(void*, int, ...);
    using perform_t = int (*)(void*);
    using getinfo_t = int (*)(void*, int, ...);
    using cleanup_t = void (*)(void*);
    using send_t = int (*)(void*, const void*, std::size_t, std::size_t*);
    using recv_t = int (*)(void*, void*, std::size_t, std::size_t*);
    using strerror_t = const char* (*)(int);
    init_t init = nullptr;
    setopt_t setopt = nullptr;
    perform_t perform = nullptr;
    getinfo_t getinfo = nullptr;
    cleanup_t cleanup = nullptr;
    send_t send = nullptr;
    recv_t recv = nullptr;
    strerror_t strerror_ = nullptr;
    bool ok = false;
    CurlWs() {
        void* h = nullptr;
#ifdef __APPLE__
        for (const char* n : {"/usr/lib/libcurl.4.dylib", "libcurl.4.dylib", "libcurl.dylib"})
#else
        for (const char* n : {"libcurl.so.4", "libcurl.so", "libcurl-gnutls.so.4"})
#endif
            if ((h = dlopen(n, RTLD_NOW))) break;
        if (!h) return;
        init = reinterpret_cast<init_t>(dlsym(h, "curl_easy_init"));
        setopt = reinterpret_cast<setopt_t>(dlsym(h, "curl_easy_setopt"));
        perform = reinterpret_cast<perform_t>(dlsym(h, "curl_easy_perform"));
        getinfo = reinterpret_cast<getinfo_t>(dlsym(h, "curl_easy_getinfo"));
        cleanup = reinterpret_cast<cleanup_t>(dlsym(h, "curl_easy_cleanup"));
        send = reinterpret_cast<send_t>(dlsym(h, "curl_easy_send"));
        recv = reinterpret_cast<recv_t>(dlsym(h, "curl_easy_recv"));
        strerror_ = reinterpret_cast<strerror_t>(dlsym(h, "curl_easy_strerror"));
        ok = init && setopt && perform && getinfo && cleanup && send && recv && strerror_;
    }
};
CurlWs& cws() {
    static CurlWs c;
    return c;
}
enum : int {
    kOptUrl = 10002, kOptConnectOnly = 141, kOptConnectTimeoutMs = 156, kOptNoSignal = 99, kOptSslVerifyPeer = 64,
    kOptSslVerifyHost = 81, kInfoActiveSocket = 0x500000 + 44, kInfoLastSocket = 0x200000 + 29
};
constexpr int kAgain = 81;  // CURLE_AGAIN
} // namespace

struct WsClient::Impl {
    void*             h = nullptr;
    int               fd = -1;
    std::mutex        io;  // TLS oturumu aynı anda iki iş parçacığından kullanılamaz
    std::atomic<bool> closing{false}, up{false};
    ws::Parser        parser;

    // io kilitliyken çağrılır.
    bool write_all_locked(const std::string& s) {
        std::size_t off = 0;
        while (off < s.size()) {
            std::size_t n = 0;
            const int rc = cws().send(h, s.data() + off, s.size() - off, &n);
            if (rc == kAgain) {
                pollfd p{fd, POLLOUT, 0};
                if (::poll(&p, 1, 5000) <= 0) return false;
                continue;
            }
            if (rc != 0) return false;
            off += n;
        }
        return true;
    }
    bool send_frame(ws::Op op, const void* p, std::size_t n) {
        if (!up || closing) return false;
        const std::string m = mask_key();
        const std::string f = ws::encode(op, p, n, reinterpret_cast<const std::uint8_t*>(m.data()));
        std::lock_guard<std::mutex> l(io);
        return write_all_locked(f);
    }
    // En çok waitMs bekler. >0 okundu, 0 zaman aşımı/veri yok, <0 bağlantı bitti.
    long read_some(char* buf, std::size_t cap, int waitMs) {
        {
            std::lock_guard<std::mutex> l(io);
            std::size_t n = 0;
            const int rc = cws().recv(h, buf, cap, &n);
            if (rc == 0) return n == 0 ? -1 : static_cast<long>(n);
            if (rc != kAgain) return -1;
        }
        pollfd p{fd, POLLIN, 0};
        const int pr = ::poll(&p, 1, waitMs);
        if (pr < 0) return -1;
        return 0;
    }
    ~Impl() {
        if (h) cws().cleanup(h);
    }
};

WsClient::WsClient() : d_(new Impl) {}
WsClient::~WsClient() = default;
bool WsClient::open() const { return d_->up && !d_->closing; }

bool WsClient::connect(const std::string& url, std::string& err, int* httpStatus, int timeoutMs) {
    if (httpStatus) *httpStatus = 0;
    Url u;
    if (!parse_ws_url(url, u, err)) return false;
    CurlWs& c = cws();
    if (!c.ok) return err = "libcurl bulunamadı (libcurl4 paketini kurun)", false;
    d_->h = c.init();
    if (!d_->h) return err = "curl_easy_init başarısız", false;
    const std::string base = std::string(u.secure ? "https://" : "http://") + u.host + ":" + std::to_string(u.port) + "/";
    c.setopt(d_->h, kOptUrl, base.c_str());
    c.setopt(d_->h, kOptConnectOnly, 1L);
    c.setopt(d_->h, kOptNoSignal, 1L);
    c.setopt(d_->h, kOptConnectTimeoutMs, static_cast<long>(timeoutMs));
    c.setopt(d_->h, kOptSslVerifyPeer, 1L);
    c.setopt(d_->h, kOptSslVerifyHost, 2L);
    const int rc = c.perform(d_->h);
    if (rc != 0) return err = std::string("röleye bağlanılamadı: ") + c.strerror_(rc), false;
    long fd = -1;
    if (c.getinfo(d_->h, kInfoActiveSocket, &fd) != 0 || fd < 0) {
        long last = -1;
        if (c.getinfo(d_->h, kInfoLastSocket, &last) != 0 || last < 0) return err = "soket alınamadı", false;
        fd = last;
    }
    d_->fd = static_cast<int>(fd);

    std::uint8_t kraw[16];
    random_bytes(kraw, sizeof(kraw));
    const std::string key = ws::base64(kraw, sizeof(kraw));
    const std::string hostHdr = u.host + ((u.secure && u.port == 443) || (!u.secure && u.port == 80) ? "" : ":" + std::to_string(u.port));
    const std::string req = "GET " + u.path + " HTTP/1.1\r\nHost: " + hostHdr +
                            "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key +
                            "\r\nSec-WebSocket-Version: 13\r\nUser-Agent: PhotonPulseLauncher/7.8\r\n\r\n";
    {
        std::lock_guard<std::mutex> l(d_->io);
        if (!d_->write_all_locked(req)) return err = "el sıkışma gönderilemedi", false;
    }
    std::string resp;
    char buf[4096];
    int waited = 0;
    std::size_t end;
    while ((end = resp.find("\r\n\r\n")) == std::string::npos) {
        if (resp.size() > 16384) return err = "röle yanıtı çok uzun", false;
        const long n = d_->read_some(buf, sizeof(buf), 200);
        if (n < 0) return err = "röle bağlantıyı kapattı", false;
        if (n == 0 && (waited += 200) > timeoutMs) return err = "röle yanıt vermedi", false;
        if (n > 0) resp.append(buf, static_cast<std::size_t>(n));
    }
    const std::string head = resp.substr(0, end);
    int status = 0;
    if (head.rfind("HTTP/1.1 ", 0) == 0 || head.rfind("HTTP/1.0 ", 0) == 0) status = std::atoi(head.c_str() + 9);
    if (status != 101) {
        if (httpStatus) *httpStatus = status;
        return err = "röle isteği reddetti (HTTP " + std::to_string(status) + ")", false;
    }
    std::string lower = head;
    for (auto& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const std::size_t a = lower.find("\r\nsec-websocket-accept:");
    if (a == std::string::npos) return err = "geçersiz el sıkışma", false;
    std::size_t vb = a + 23;
    while (vb < head.size() && head[vb] == ' ') ++vb;
    const std::size_t ve = head.find("\r\n", vb);
    std::string got = head.substr(vb, ve == std::string::npos ? std::string::npos : ve - vb);
    while (!got.empty() && got.back() == ' ') got.pop_back();
    if (got != ws::accept_key(key)) return err = "geçersiz el sıkışma anahtarı", false;
    d_->parser.feed(resp.data() + end + 4, resp.size() - end - 4);
    d_->up = true;
    return true;
}

bool WsClient::send_binary(const void* p, std::size_t n) { return d_->send_frame(ws::kBinary, p, n); }
bool WsClient::send_text(const std::string& s) { return d_->send_frame(ws::kText, s.data(), s.size()); }

WsClient::Rx WsClient::recv(std::string& out) {
    char buf[65536];
    for (;;) {
        if (!d_->up || d_->closing) return Rx::Closed;
        ws::Op op;
        std::string err;
        const auto r = d_->parser.next(op, out, err);
        if (r == ws::Parser::kError) {
            close();
            return Rx::Closed;
        }
        if (r == ws::Parser::kMessage) {
            if (op == ws::kBinary) return Rx::Binary;
            if (op == ws::kText) return Rx::Text;
            if (op == ws::kPing) {
                d_->send_frame(ws::kPong, out.data(), out.size());
                continue;
            }
            if (op == ws::kClose) {
                close();
                return Rx::Closed;
            }
            continue;  // pong
        }
        const long n = d_->read_some(buf, sizeof(buf), 100);
        if (n < 0) {
            d_->up = false;
            return Rx::Closed;
        }
        if (n > 0) d_->parser.feed(buf, static_cast<std::size_t>(n));
    }
}

void WsClient::close() {
    if (d_->closing.exchange(true)) return;
    if (!d_->up) return;
    const std::string m = mask_key();
    const std::uint8_t code[2] = {0x03, 0xE8};  // 1000
    const std::string f = ws::encode(ws::kClose, code, 2, reinterpret_cast<const std::uint8_t*>(m.data()));
    std::lock_guard<std::mutex> l(d_->io);
    d_->write_all_locked(f);
}

#endif

} // namespace hl
