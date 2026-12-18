// net.cpp — bkz. net.h
#include "net.h"

#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#include "secure.h"
#include "sha256.h"

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <io.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace hl {
namespace {

constexpr const char* kAgent = "PhotonPulseLauncher/6.2";

// Gövde alıcı: belleğe ya da dosyaya yazar (indirmede SHA-1 akış hâlinde hesaplanır). limit aşılırsa yazma durur.
struct Sink {
    std::string* mem = nullptr;
    FILE*        file = nullptr;
    Sha1*        sha = nullptr;
    const std::atomic<bool>* cancel = nullptr;
    std::size_t  limit = kNetMaxMemBody;
    std::size_t  got = 0;
    bool         tooBig = false;
    long long    base = 0;   // v7.1 kaldığı yerden indirme: dosyada zaten olan bayt (Range)
    Sha1         shaBase;    // o baytların özet durumu (yönlendirmede geri dönülür)
    // v7.3 akış modu: fn doluysa gövde ona verilir; başlıklar ilk parçadan önce hdrFn'e (son yanıtın başlıkları).
    const StreamHandler* stream = nullptr;
    std::vector<std::pair<std::string, std::string>> hdrs;
    bool         hdrSent = false;
    int          hstatus = 0;  // son durum satırının kodu (yönlendirme/hata gövdesi akışa verilmez)
    void header_line(std::string line) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (line.rfind("HTTP/", 0) == 0 || line.rfind("ICY ", 0) == 0) {
            hdrs.clear();
            const std::size_t sp = line.find(' ');
            hstatus = sp == std::string::npos ? 0 : std::atoi(line.c_str() + sp + 1);
            return;
        }
        const std::size_t c = line.find(':');
        if (c == std::string::npos || c == 0) return;
        std::string k = line.substr(0, c), v = line.substr(c + 1);
        for (auto& ch : k) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        const std::size_t b = v.find_first_not_of(" \t"), e = v.find_last_not_of(" \t");
        v = b == std::string::npos ? std::string() : v.substr(b, e - b + 1);
        if (hdrs.size() < 128) hdrs.emplace_back(k, v);
    }
    bool write(const char* p, std::size_t n) {
        if (cancel && cancel->load()) return false;
        if (stream) {
            if (hstatus < 200 || hstatus >= 300) return true;  // yönlendirme ya da hata gövdesi: atılır
            if (!hdrSent) {
                hdrSent = true;
                if (stream->on_header)
                    for (const auto& [k, v] : hdrs) stream->on_header(k, v);
            }
            got += n;
            return stream->on_data ? stream->on_data(p, n) : true;
        }
        if (n > limit - got) return tooBig = true, false;
        got += n;
        if (sha) sha->update(p, n);
        if (mem) mem->append(p, n);
        if (file && std::fwrite(p, 1, n, file) != n) return false;
        return true;
    }
    // Yönlendirme yanıtının gövdesi atılır: yeni adreste baştan başlanır.
    bool reset() {
        got = 0, tooBig = false;
        hdrs.clear(), hdrSent = false;
        if (mem) mem->clear();
        if (sha) *sha = shaBase;
        if (file) {
            std::fflush(file);
#ifdef _WIN32
            if (_chsize_s(_fileno(file), base) != 0) return false;
            if (_fseeki64(file, base, SEEK_SET) != 0) return false;
#else
            if (ftruncate(fileno(file), static_cast<off_t>(base)) != 0) return false;
            if (fseeko(file, static_cast<off_t>(base), SEEK_SET) != 0) return false;
#endif
        }
        return true;
    }
};

bool is_redirect(int st) { return st == 301 || st == 302 || st == 303 || st == 307 || st == 308; }

std::string lower_s(std::string v) {
    for (auto& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return v;
}

#ifdef _WIN32
std::wstring W(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string last_error(const char* what) { return std::string(what) + " (hata " + std::to_string(GetLastError()) + ")"; }

HINTERNET session() {
    static HINTERNET s = WinHttpOpen(W(kAgent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    return s;
}

// Tek adım (yönlendirme izlenmez): 3xx'te location doldurulur.
int request(const char* method, const std::string& url, const std::string* body, const std::vector<std::string>& headers,
            Sink& sink, std::string& err, std::string& location) {
    const std::wstring wurl = W(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256], path[4096];
    uc.lpszHostName = host, uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path, uc.dwUrlPathLength = 4096;
    wchar_t extra[8192];
    uc.lpszExtraInfo = extra, uc.dwExtraInfoLength = 8192;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        err = "Gecersiz adres: " + url;
        return 0;
    }
    HINTERNET s = session();
    if (!s) {
        err = last_error("WinHttpOpen");
        return 0;
    }
    WinHttpSetTimeouts(s, 10000, 15000, 30000, 60000);
    HINTERNET c = WinHttpConnect(s, std::wstring(host, uc.dwHostNameLength).c_str(), uc.nPort, 0);
    if (!c) {
        err = last_error("Baglanti kurulamadi");
        return 0;
    }
    const std::wstring obj = std::wstring(path, uc.dwUrlPathLength) + std::wstring(extra, uc.dwExtraInfoLength);
    HINTERNET r = WinHttpOpenRequest(c, W(method).c_str(), obj.c_str(), nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    int status = 0;
    if (!r) {
        err = last_error("Istek acilamadi");
        WinHttpCloseHandle(c);
        return 0;
    }
    // Yönlendirmeler elle izlenir (net_url_ok); TLS doğrulama bayrakları hiçbir yerde gevşetilmez.
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
    std::wstring hdr;
    for (const auto& h : headers) hdr += W(h) + L"\r\n";
    const DWORD blen = body ? static_cast<DWORD>(body->size()) : 0;
    bool ok = WinHttpSendRequest(r, hdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdr.c_str(),
                                 hdr.empty() ? 0 : static_cast<DWORD>(-1L), body ? const_cast<char*>(body->data()) : nullptr,
                                 blen, blen, 0) &&
              WinHttpReceiveResponse(r, nullptr);
    if (ok) {
        DWORD code = 0, sz = sizeof(code);
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                            &sz, WINHTTP_NO_HEADER_INDEX);
        status = static_cast<int>(code);
        if (is_redirect(status)) {
            DWORD len = 0;
            WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &len,
                                WINHTTP_NO_HEADER_INDEX);
            if (len > 0 && len < 16384) {
                std::wstring loc(len / sizeof(wchar_t) + 1, L'\0');
                if (WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc.data(), &len,
                                        WINHTTP_NO_HEADER_INDEX)) {
                    loc.resize(len / sizeof(wchar_t));
                    const int n = WideCharToMultiByte(CP_UTF8, 0, loc.data(), static_cast<int>(loc.size()), nullptr, 0, nullptr, nullptr);
                    location.assign(static_cast<std::size_t>(n), '\0');
                    WideCharToMultiByte(CP_UTF8, 0, loc.data(), static_cast<int>(loc.size()), location.data(), n, nullptr, nullptr);
                }
            }
            WinHttpCloseHandle(r);
            WinHttpCloseHandle(c);
            return status;
        }
        if (sink.stream) {
            DWORD hl = 0;
            WinHttpQueryHeaders(r, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &hl,
                                WINHTTP_NO_HEADER_INDEX);
            if (hl > 0 && hl < 65536) {
                std::wstring raw(hl / sizeof(wchar_t) + 1, L'\0');
                if (WinHttpQueryHeaders(r, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, raw.data(), &hl,
                                        WINHTTP_NO_HEADER_INDEX)) {
                    raw.resize(hl / sizeof(wchar_t));
                    const int n = WideCharToMultiByte(CP_UTF8, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0, nullptr, nullptr);
                    std::string u(static_cast<std::size_t>(n), '\0');
                    WideCharToMultiByte(CP_UTF8, 0, raw.data(), static_cast<int>(raw.size()), u.data(), n, nullptr, nullptr);
                    std::size_t a = 0;
                    while (a < u.size()) {
                        std::size_t e = u.find('\n', a);
                        if (e == std::string::npos) e = u.size();
                        sink.header_line(u.substr(a, e - a));
                        a = e + 1;
                    }
                }
            }
        }
        char buf[65536];
        for (;;) {
            DWORD got = 0;
            if (!WinHttpReadData(r, buf, sizeof(buf), &got)) {
                err = last_error("Okuma hatasi");
                status = 0;
                break;
            }
            if (got == 0) break;
            if (!sink.write(buf, got)) {
                err = sink.tooBig ? "yanit boyut sinirini asiyor" : "iptal edildi ya da yazilamadi";
                status = 0;
                break;
            }
        }
    } else {
        err = last_error("Istek gonderilemedi");
    }
    WinHttpCloseHandle(r);
    WinHttpCloseHandle(c);
    return status;
}
#else
// libcurl yalnızca gerekli birkaç sembolle, çalışma anında yüklenir (libcurl.so.4 çoğu dağıtımda kuruludur).
struct Curl {
    using init_t = void* (*)();
    using setopt_t = int (*)(void*, int, ...);
    using perform_t = int (*)(void*);
    using getinfo_t = int (*)(void*, int, ...);
    using cleanup_t = void (*)(void*);
    using slist_append_t = void* (*)(void*, const char*);
    using slist_free_t = void (*)(void*);
    using strerror_t = const char* (*)(int);
    init_t init = nullptr;
    setopt_t setopt = nullptr;
    perform_t perform = nullptr;
    getinfo_t getinfo = nullptr;
    cleanup_t cleanup = nullptr;
    slist_append_t slist_append = nullptr;
    slist_free_t slist_free = nullptr;
    strerror_t strerror_ = nullptr;
    std::string err;
    bool ok = false;
    Curl() {
        void* h = nullptr;
#ifdef __APPLE__
        // v7.0 macOS: sistem libcurl'ü (Secure Transport / LibreSSL, sistem sertifika deposu) her kurulumda var.
        for (const char* n : {"/usr/lib/libcurl.4.dylib", "libcurl.4.dylib", "libcurl.dylib"})
#else
        for (const char* n : {"libcurl.so.4", "libcurl.so", "libcurl-gnutls.so.4"})
#endif
            if ((h = dlopen(n, RTLD_NOW))) break;
        if (!h) {
            err = "libcurl bulunamadi (libcurl4 paketini kurun)";
            return;
        }
        init = reinterpret_cast<init_t>(dlsym(h, "curl_easy_init"));
        setopt = reinterpret_cast<setopt_t>(dlsym(h, "curl_easy_setopt"));
        perform = reinterpret_cast<perform_t>(dlsym(h, "curl_easy_perform"));
        getinfo = reinterpret_cast<getinfo_t>(dlsym(h, "curl_easy_getinfo"));
        cleanup = reinterpret_cast<cleanup_t>(dlsym(h, "curl_easy_cleanup"));
        slist_append = reinterpret_cast<slist_append_t>(dlsym(h, "curl_slist_append"));
        slist_free = reinterpret_cast<slist_free_t>(dlsym(h, "curl_slist_free_all"));
        strerror_ = reinterpret_cast<strerror_t>(dlsym(h, "curl_easy_strerror"));
        ok = init && setopt && perform && getinfo && cleanup && slist_append && slist_free && strerror_;
        if (!ok) err = "libcurl sembolleri eksik";
    }
};
Curl& curl() {
    static Curl c;
    return c;
}
enum : int {
    kOptWriteData = 10001, kOptUrl = 10002, kOptPostFields = 10015, kOptUserAgent = 10018, kOptHttpHeader = 10023,
    kOptCustomRequest = 10036, kOptWriteFunction = 20011, kOptTimeout = 13, kOptFollow = 52, kOptPostFieldSize = 60,
    kOptConnectTimeout = 78, kOptNoSignal = 99, kInfoResponseCode = 0x200002, kInfoRedirectUrl = 0x100000 + 31,
    kOptSslVerifyPeer = 64, kOptSslVerifyHost = 81, kOptProtocols = 181, kOptRedirProtocols = 182, kOptProtocolsStr = 10318,
    kOptRedirProtocolsStr = 10319, kOptMaxFileSizeLarge = 30117, kOptHeaderFunction = 20079, kOptHeaderData = 10029,
    kOptLowSpeedLimit = 19, kOptLowSpeedTime = 20
};
constexpr long kProtoHttp = 1, kProtoHttps = 2;
std::size_t on_write(char* p, std::size_t sz, std::size_t n, void* ud) {
    return static_cast<Sink*>(ud)->write(p, sz * n) ? sz * n : 0;
}
std::size_t on_header(char* p, std::size_t sz, std::size_t n, void* ud) {
    static_cast<Sink*>(ud)->header_line(std::string(p, sz * n));
    return sz * n;
}
int request(const char* method, const std::string& url, const std::string* body, const std::vector<std::string>& headers,
            Sink& sink, std::string& err, std::string& location) {
    Curl& c = curl();
    if (!c.ok) {
        err = c.err;
        return 0;
    }
    void* h = c.init();
    if (!h) {
        err = "curl_easy_init basarisiz";
        return 0;
    }
    void* list = nullptr;
    for (const auto& x : headers) list = c.slist_append(list, x.c_str());
    c.setopt(h, kOptUrl, url.c_str());
    c.setopt(h, kOptUserAgent, kAgent);
    c.setopt(h, kOptFollow, 0L);  // yönlendirmeler elle izlenir (net_url_ok)
    c.setopt(h, kOptSslVerifyPeer, 1L);
    c.setopt(h, kOptSslVerifyHost, 2L);
    if (c.setopt(h, kOptProtocolsStr, "http,https") != 0) c.setopt(h, kOptProtocols, kProtoHttp | kProtoHttps);
    if (c.setopt(h, kOptRedirProtocolsStr, "https") != 0) c.setopt(h, kOptRedirProtocols, kProtoHttps);
    c.setopt(h, kOptNoSignal, 1L);
    c.setopt(h, kOptConnectTimeout, 15L);
    if (sink.stream) {
        // Radyo akışı sonsuzdur: toplam süre sınırı yok, 20 sn boyunca saniyede 1 bayttan az gelirse kopar.
        c.setopt(h, kOptTimeout, 0L);
        c.setopt(h, kOptLowSpeedLimit, 1L);
        c.setopt(h, kOptLowSpeedTime, 20L);
        c.setopt(h, kOptHeaderFunction, &on_header);
        c.setopt(h, kOptHeaderData, &sink);
    } else {
        c.setopt(h, kOptTimeout, 600L);
    }
    c.setopt(h, kOptWriteFunction, &on_write);
    c.setopt(h, kOptWriteData, &sink);
    if (list) c.setopt(h, kOptHttpHeader, list);
    if (body) {
        c.setopt(h, kOptPostFieldSize, static_cast<long>(body->size()));
        c.setopt(h, kOptPostFields, body->data());
    }
    if (std::strcmp(method, "GET") != 0 && std::strcmp(method, "POST") != 0) c.setopt(h, kOptCustomRequest, method);
    const int rc = c.perform(h);
    long code = 0;
    if (rc == 0) {
        c.getinfo(h, kInfoResponseCode, &code);
        if (is_redirect(static_cast<int>(code))) {
            const char* loc = nullptr;
            if (c.getinfo(h, kInfoRedirectUrl, &loc) == 0 && loc) location = loc;
        }
    } else {
        err = sink.tooBig ? "yanit boyut sinirini asiyor" : c.strerror_(rc);
    }
    if (list) c.slist_free(list);
    c.cleanup(h);
    return rc == 0 ? static_cast<int>(code) : 0;
}
#endif

// Politika + elle yönlendirme: her adımda adres denetlenir, ana makine değişirse kimlik başlıkları düşer.
int follow(std::string method, const std::string& url0, const std::string* body, std::vector<std::string> headers, Sink& sink,
           std::string& err, const NetPolicy& pol) {
    std::string url = url0, from;
    for (int hop = 0;; ++hop) {
        if (!net_url_ok(from, url, pol, err)) return 0;
        std::string loc;
        const int st = request(method.c_str(), url, body, headers, sink, err, loc);
        if (!is_redirect(st)) return st;
        if (hop >= kNetMaxRedirects) return err = "cok fazla yonlendirme", 0;
        const std::string next = net_resolve_location(url, loc);
        if (next.empty()) return err = "gecersiz yonlendirme adresi", 0;
        if (url_host(next) != url_host(url)) {
            std::vector<std::string> keep;
            for (const auto& hd : headers) {
                const std::string l = lower_s(hd);
                if (l.rfind("authorization:", 0) != 0 && l.rfind("x-ppl-device:", 0) != 0) keep.push_back(hd);
            }
            headers.swap(keep);
        }
        if (st == 303 || ((st == 301 || st == 302) && method == "POST")) method = "GET", body = nullptr;
        if (!sink.reset()) return err = "gecici dosya sifirlanamadi", 0;
        from = url, url = next;
    }
}

HttpResult mem_request(const char* method, const std::string& url, const std::string* body, const std::vector<std::string>& h) {
    HttpResult r;
    Sink s;
    s.mem = &r.body;
    r.status = follow(method, url, body, h, s, r.err, NetPolicy{});
    if (r.status && !r.ok() && r.err.empty()) r.err = "HTTP " + std::to_string(r.status);
    return r;
}

} // namespace

std::string net_resolve_location(const std::string& base, const std::string& loc) {
    if (loc.empty() || loc.size() > 8192) return "";
    if (loc.rfind("https://", 0) == 0 || loc.rfind("http://", 0) == 0) return loc;
    const std::size_t scheme = base.find("://");
    if (scheme == std::string::npos) return "";
    if (loc.rfind("//", 0) == 0) return base.substr(0, scheme + 1) + loc;  // şemaya göreli
    const std::size_t pathAt = base.find('/', scheme + 3);
    const std::string origin = base.substr(0, pathAt);
    if (loc[0] == '/') return origin + loc;
    if (loc.find(':') != std::string::npos && loc.find(':') < loc.find_first_of("/?#")) return "";  // başka şema (file:, data:)
    std::string dir = pathAt == std::string::npos ? "/" : base.substr(pathAt, base.find_first_of("?#", pathAt) - pathAt);
    dir = dir.substr(0, dir.rfind('/') + 1);
    return origin + dir + loc;
}

bool net_url_ok(const std::string& fromUrl, const std::string& url, const NetPolicy& pol, std::string& err) {
    if (!url_allowed(url, true)) return err = "guvensiz adres reddedildi (yalnizca https): " + url.substr(0, 200), false;
    if (!fromUrl.empty() && fromUrl.rfind("https://", 0) == 0 && url.rfind("https://", 0) != 0)
        return err = "https'ten http'ye yonlendirme reddedildi", false;
    if (!pol.pinHost.empty() && (url.rfind("https://", 0) != 0 || !host_matches(url_host(url), pol.pinHost)))
        return err = "izin verilmeyen sunucu reddedildi (yalnizca " + pol.pinHost + "): " + url_host(url), false;
    return true;
}

HttpResult http_get(const std::string& url, const std::vector<std::string>& headers) {
    return mem_request("GET", url, nullptr, headers);
}

HttpResult http_post(const std::string& url, const std::string& body, const std::string& contentType,
                     const std::vector<std::string>& headers) {
    std::vector<std::string> h = headers;
    h.push_back("Content-Type: " + contentType);
    return mem_request("POST", url, &body, h);
}

HttpResult http_send(const std::string& method, const std::string& url, const std::string& body,
                     const std::string& contentType, const std::vector<std::string>& headers) {
    std::vector<std::string> h = headers;
    const bool hasBody = !body.empty() || !contentType.empty();
    if (!contentType.empty()) h.push_back("Content-Type: " + contentType);
    return mem_request(method.c_str(), url, hasBody ? &body : nullptr, h);
}

bool http_download(const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err,
                   const std::atomic<bool>* cancel, const NetPolicy* pol) {
    const NetPolicy p = pol ? *pol : NetPolicy{};
    if (!net_url_ok("", url, p, err)) return false;
    std::error_code ec;
    fs::create_directories(dst.parent_path(), ec);
    const fs::path tmp = dst.string() + ".part";
    const std::size_t limit = p.maxBytes ? p.maxBytes : kNetMaxFileBody;
    // v7.1 kaldığı yerden devam: önceki denemenin .part dosyası varsa (ağ kopması/iptal) Range ile kalan istenir.
    const auto have = fs::exists(tmp, ec) ? fs::file_size(tmp, ec) : 0;
    const long long base = (!ec && have > 0 && have < limit) ? static_cast<long long>(have) : 0;
#ifdef _WIN32
    FILE* f = _wfopen(tmp.wstring().c_str(), base ? L"r+b" : L"w+b");
#else
    FILE* f = std::fopen(tmp.c_str(), base ? "r+b" : "w+b");
#endif
    if (!f) {
        err = "Yazilamadi: " + U(tmp);
        return false;
    }
    Sha1 sha;
    if (base) {  // var olan baytların özeti; sonra sona konumlan
        char buf[1 << 16];
        std::size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) sha.update(buf, n);
#ifdef _WIN32
        _fseeki64(f, base, SEEK_SET);
#else
        fseeko(f, static_cast<off_t>(base), SEEK_SET);
#endif
    }
    Sink s;
    s.file = f;
    s.sha = &sha;
    s.shaBase = sha;
    s.base = base;
    s.cancel = cancel;
    s.limit = limit - static_cast<std::size_t>(base);
    std::vector<std::string> headers;
    if (base) headers.push_back("Range: bytes=" + std::to_string(base) + "-");
    const int st = follow("GET", url, nullptr, headers, s, err, p);
    std::fclose(f);
    if (base && (st == 200 || st == 416)) {
        // Sunucu aralığı desteklemiyor (tam dosya gönderdi) ya da .part geçersiz: baştan indir.
        fs::remove(tmp, ec);
        err.clear();
        return http_download(url, dst, sha1, err, cancel, pol);
    }
    if (st == 0) {  // ağ hatası/iptal: .part kalır, bir sonraki deneme kaldığı yerden sürer
        if (s.tooBig) fs::remove(tmp, ec);
        if (err.empty()) err = "baglanti kesildi: " + url;
        return false;
    }
    if (st < 200 || st >= 300 || (base && st != 206)) {
        if (err.empty()) err = "HTTP " + std::to_string(st) + ": " + url;
        fs::remove(tmp, ec);
        return false;
    }
    if (!sha1.empty()) {
        const std::string got = sha.hex();
        if (got != sha1) {
            err = "SHA-1 uyusmuyor: " + U(dst.filename()) + " (" + got + " != " + sha1 + ")";
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, dst, ec);
    if (ec) {
        fs::remove(dst, ec);
        fs::rename(tmp, dst, ec);
    }
    if (ec) {
        err = "Tasinamadi: " + U(dst) + " (" + ec.message() + ")";
        return false;
    }
    return true;
}

int http_stream(const std::string& url, const std::vector<std::string>& headers, const StreamHandler& h, std::string& err,
                const std::atomic<bool>* cancel) {
    Sink s;
    s.stream = &h;
    s.cancel = cancel;
    s.limit = static_cast<std::size_t>(-1);
    const int st = follow("GET", url, nullptr, headers, s, err, NetPolicy{});
    if (st && (st < 200 || st >= 300) && err.empty()) err = "HTTP " + std::to_string(st);
    return st;
}

std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~')
            o += static_cast<char>(c);
        else
            o += '%', o += hex[c >> 4], o += hex[c & 15];
    }
    return o;
}

bool net_available(std::string& err) {
#ifdef _WIN32
    (void)err;
    return true;
#else
    err = curl().err;
    return curl().ok;
#endif
}

} // namespace hl
