// discord_rpc.cpp — bkz. discord_rpc.h
#include "discord_rpc.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "json.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace hl {

std::string discord_frame(std::uint32_t op, const std::string& json) {
    std::string f(8, '\0');
    const std::uint32_t n = static_cast<std::uint32_t>(json.size());
    for (int i = 0; i < 4; ++i) f[static_cast<std::size_t>(i)] = static_cast<char>(op >> (8 * i) & 0xff);
    for (int i = 0; i < 4; ++i) f[static_cast<std::size_t>(4 + i)] = static_cast<char>(n >> (8 * i) & 0xff);
    return f + json;
}

std::string discord_activity_json(long pid, const std::string& details, const std::string& state, long long start,
                                  const std::string& nonce) {
    std::string act = "{";
    if (!details.empty()) act += "\"details\":\"" + json_escape(details.substr(0, 120)) + "\",";
    if (!state.empty()) act += "\"state\":\"" + json_escape(state.substr(0, 120)) + "\",";
    if (start > 0) act += "\"timestamps\":{\"start\":" + std::to_string(start) + "},";
    act += "\"assets\":{\"large_image\":\"ppl\",\"large_text\":\"Photon Pulse Launcher\"},"
           "\"buttons\":[{\"label\":\"Photon Pulse Launcher\",\"url\":\"https://omer-faruk-g.github.io/Photon-Pulse-Launcher/\"}]}";
    return "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(pid) + ",\"activity\":" + act + "},\"nonce\":\"" +
           json_escape(nonce) + "\"}";
}

std::string discord_clear_json(long pid, const std::string& nonce) {
    return "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(pid) + "},\"nonce\":\"" + json_escape(nonce) + "\"}";
}

const char* discord_builtin_app_id() {
#ifdef PPL_DISCORD_APP_ID
    return PPL_DISCORD_APP_ID;
#else
    return "";
#endif
}

namespace {

long self_pid() {
#ifdef _WIN32
    return static_cast<long>(GetCurrentProcessId());
#else
    return static_cast<long>(getpid());
#endif
}

class Pipe {
public:
    ~Pipe() { close(); }
    bool open() {
#ifdef _WIN32
        for (int i = 0; i < 10; ++i) {
            const std::wstring name = L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring(i);
            h_ = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h_ != INVALID_HANDLE_VALUE) return true;
        }
        return false;
#else
        std::string base;
        for (const char* k : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"})
            if (const char* v = std::getenv(k); v && *v) {
                base = v;
                break;
            }
        if (base.empty()) base = "/tmp";
        for (const char* sub : {"", "/app/com.discordapp.Discord", "/snap.discord", "/.flatpak/dev.vencord.Vesktop/xdg-run"})
            for (int i = 0; i < 10; ++i) {
                const std::string path = base + sub + "/discord-ipc-" + std::to_string(i);
                sockaddr_un a{};
                if (path.size() >= sizeof(a.sun_path)) continue;
                a.sun_family = AF_UNIX;
                std::snprintf(a.sun_path, sizeof(a.sun_path), "%s", path.c_str());
                fd_ = socket(AF_UNIX, SOCK_STREAM, 0);
                if (fd_ < 0) return false;
#ifdef SO_NOSIGPIPE
                int one = 1;
                setsockopt(fd_, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
                if (connect(fd_, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0) return true;
                ::close(fd_), fd_ = -1;
            }
        return false;
#endif
    }
    void close() {
#ifdef _WIN32
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_), h_ = INVALID_HANDLE_VALUE;
#else
        if (fd_ >= 0) ::close(fd_), fd_ = -1;
#endif
    }
    bool write(const std::string& d) {
#ifdef _WIN32
        DWORD w = 0;
        return h_ != INVALID_HANDLE_VALUE && WriteFile(h_, d.data(), static_cast<DWORD>(d.size()), &w, nullptr) && w == d.size();
#else
        if (fd_ < 0) return false;
#ifdef MSG_NOSIGNAL
        const int flags = MSG_NOSIGNAL;
#else
        const int flags = 0;
#endif
        return send(fd_, d.data(), d.size(), flags) == static_cast<ssize_t>(d.size());
#endif
    }
    // Bir çerçeveyi okur (yanıtı yalnızca boşaltmak için; içerik kullanılmaz).
    bool read_frame() {
        char hdr[8];
        if (!read_n(hdr, 8)) return false;
        std::uint32_t n = 0;
        for (int i = 0; i < 4; ++i) n |= static_cast<std::uint32_t>(static_cast<unsigned char>(hdr[4 + i])) << (8 * i);
        if (n > (1u << 20)) return false;
        std::string body(n, '\0');
        return n == 0 || read_n(&body[0], n);
    }

private:
    bool read_n(char* p, std::size_t n) {
        while (n > 0) {
#ifdef _WIN32
            DWORD r = 0;
            if (!ReadFile(h_, p, static_cast<DWORD>(n), &r, nullptr) || r == 0) return false;
#else
            const ssize_t r = recv(fd_, p, n, 0);
            if (r <= 0) return false;
#endif
            p += r, n -= static_cast<std::size_t>(r);
        }
        return true;
    }
#ifdef _WIN32
    HANDLE h_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
};

} // namespace

struct DiscordRpc::Impl {
    std::mutex m;
    std::condition_variable cv;
    std::thread t;
    bool quit = false, dirty = false, has = false;
    std::string appId, details, state;
    long long start = 0;
    std::atomic<bool> up{false};
    int nonce = 0;

    void run() {
        Pipe pipe;
        bool open = false;
        auto next_try = std::chrono::steady_clock::now();
        std::unique_lock<std::mutex> lk(m);
        while (!quit) {
            if (!open && std::chrono::steady_clock::now() >= next_try) {
                lk.unlock();
                open = pipe.open() && pipe.write(discord_frame(0, "{\"v\":1,\"client_id\":\"" + json_escape(appId) + "\"}")) && pipe.read_frame();
                lk.lock();
                if (!open) pipe.close(), next_try = std::chrono::steady_clock::now() + std::chrono::seconds(30);
                else dirty = true;
                up = open;
            }
            if (open && dirty) {
                const std::string body = has ? discord_activity_json(self_pid(), details, state, start, std::to_string(++nonce))
                                             : discord_clear_json(self_pid(), std::to_string(++nonce));
                dirty = false;
                lk.unlock();
                const bool ok = pipe.write(discord_frame(1, body)) && pipe.read_frame();
                lk.lock();
                if (!ok) open = false, up = false, pipe.close(), dirty = true, next_try = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            }
            cv.wait_for(lk, std::chrono::seconds(open ? 60 : 30), [&] { return quit || dirty; });
        }
        if (open) pipe.write(discord_frame(1, discord_clear_json(self_pid(), "son")));
        up = false;
    }
};

DiscordRpc::DiscordRpc() : p_(new Impl) {}
DiscordRpc::~DiscordRpc() { stop(); }

void DiscordRpc::start(const std::string& appId) {
    stop();
    if (appId.empty() || appId.size() > 32 || appId.find_first_not_of("0123456789") != std::string::npos) return;
    p_->quit = false;
    p_->appId = appId;
    p_->t = std::thread([this] { p_->run(); });
}

void DiscordRpc::stop() {
    if (!p_->t.joinable()) return;
    {
        std::lock_guard<std::mutex> g(p_->m);
        p_->quit = true;
    }
    p_->cv.notify_all();
    p_->t.join();
}

void DiscordRpc::set(const std::string& details, const std::string& state, long long startUnix) {
    {
        std::lock_guard<std::mutex> g(p_->m);
        p_->details = details, p_->state = state, p_->start = startUnix, p_->has = true, p_->dirty = true;
    }
    p_->cv.notify_all();
}

void DiscordRpc::clear() {
    {
        std::lock_guard<std::mutex> g(p_->m);
        p_->has = false, p_->dirty = true;
    }
    p_->cv.notify_all();
}

bool DiscordRpc::connected() const { return p_->up; }

} // namespace hl
