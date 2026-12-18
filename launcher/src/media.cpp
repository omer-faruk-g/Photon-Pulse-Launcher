// media.cpp — bkz. media.h
#include "media.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

namespace hl::media {
namespace {

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n' || s.back() == '\t')) s.pop_back();
    std::size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t')) ++b;
    return s.substr(b);
}

void split_dash(const std::string& t, std::string& artist, std::string& title) {
    const std::size_t d = t.find(" - ");
    if (d == std::string::npos) artist.clear(), title = t;
    else artist = t.substr(0, d), title = t.substr(d + 3);
}

std::vector<std::string> split_tab(const std::string& s) {
    std::vector<std::string> r;
    std::size_t a = 0;
    for (;;) {
        const std::size_t e = s.find('\t', a);
        r.push_back(s.substr(a, e == std::string::npos ? std::string::npos : e - a));
        if (e == std::string::npos) break;
        a = e + 1;
    }
    return r;
}

#ifndef _WIN32
// Komutu kabuk olmadan değil, sabit metinle çalıştırır (kullanıcı girdisi hiçbir zaman komuta girmez).
std::string run(const char* cmd, bool& ok) {
    std::string out;
    FILE* f = popen(cmd, "r");
    ok = f != nullptr;
    if (!f) return out;
    char buf[512];
    while (out.size() < 4096 && std::fgets(buf, sizeof(buf), f)) out += buf;
    ok = pclose(f) == 0;
    return out;
}
bool have(const char* tool) {
    bool ok = false;
    run((std::string("command -v ") + tool + " >/dev/null 2>&1").c_str(), ok);
    return ok;
}
#endif

} // namespace

bool parse_window_title(const std::string& exe, const std::string& t0, Info& out) {
    const std::string t = trim(t0);
    if (t.empty()) return false;
    if (exe == "spotify.exe") {
        out.found = true, out.app = "Spotify";
        // Duraklatılmışken başlık "Spotify", "Spotify Free" ya da "Spotify Premium" olur.
        if (t.rfind("Spotify", 0) == 0 && t.find(" - ") == std::string::npos) {
            out.playing = false, out.hasMeta = false;
            return true;
        }
        if (t.find(" - ") == std::string::npos) return false;  // yardımcı pencereler
        split_dash(t, out.artist, out.title);
        out.playing = true, out.hasMeta = true;
        return true;
    }
    static const char* kBrowsers[] = {"chrome.exe", "msedge.exe", "firefox.exe", "opera.exe", "brave.exe", "vivaldi.exe"};
    bool browser = false;
    for (const char* b : kBrowsers) browser |= exe == b;
    if (!browser) return false;
    // "<başlık> - YouTube Music - Google Chrome" | "<başlık> - YouTube - Mozilla Firefox" | "(3) <başlık> - YouTube ..."
    for (const char* tag : {" - YouTube Music", " - YouTube"}) {
        const std::size_t p = t.rfind(tag);
        if (p == std::string::npos || p == 0) continue;
        const std::string after = t.substr(p + std::strlen(tag));
        if (!after.empty() && after.rfind(" - ", 0) != 0 && after.rfind(" \xE2\x80\x94 ", 0) != 0) continue;  // "YouTube Kids" vb.
        std::string name = t.substr(0, p);
        if (name.size() > 3 && name[0] == '(') {  // bildirim sayacı "(3) "
            const std::size_t c = name.find(") ");
            if (c != std::string::npos && c < 6) name = name.substr(c + 2);
        }
        out.found = true, out.hasMeta = true, out.playing = true;
        out.app = std::strcmp(tag, " - YouTube Music") == 0 ? "YouTube Music" : "YouTube";
        split_dash(name, out.artist, out.title);
        return true;
    }
    return false;
}

bool parse_playerctl(const std::string& line, Info& out) {
    const auto f = split_tab(trim(line));
    if (f.size() < 4 || f[0].empty()) return false;
    out.found = true;
    out.playing = f[0] == "Playing";
    std::string app = f[1];
    if (app == "spotify") app = "Spotify";
    else if (app.rfind("chromium", 0) == 0 || app.rfind("chrome", 0) == 0 || app.rfind("firefox", 0) == 0) app = "Tarayici";
    out.app = app;
    out.artist = f[2], out.title = f[3];
    out.hasMeta = !out.title.empty();
    return true;
}

bool parse_osascript(const std::string& line, const std::string& app, Info& out) {
    const auto f = split_tab(trim(line));
    if (f.size() < 3 || f[0].empty()) return false;
    out.found = true, out.app = app;
    out.playing = f[0] == "playing";
    out.artist = f[1], out.title = f[2];
    out.hasMeta = !out.title.empty();
    return true;
}

#ifdef _WIN32
namespace {
std::string utf8(const wchar_t* w, int n) {
    const int k = WideCharToMultiByte(CP_UTF8, 0, w, n, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(k > 0 ? k : 0), '\0');
    if (k > 0) WideCharToMultiByte(CP_UTF8, 0, w, n, s.data(), k, nullptr, nullptr);
    return s;
}
struct Enum {
    Info spotify, youtube;
};
BOOL CALLBACK on_window(HWND h, LPARAM lp) {
    auto* e = reinterpret_cast<Enum*>(lp);
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    wchar_t wt[512];
    const int n = GetWindowTextW(h, wt, 512);
    if (n <= 0) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return TRUE;
    wchar_t path[MAX_PATH];
    DWORD len = MAX_PATH;
    std::string exe;
    if (QueryFullProcessImageNameW(p, 0, path, &len)) {
        exe = utf8(path, static_cast<int>(len));
        const std::size_t s = exe.find_last_of("\\/");
        if (s != std::string::npos) exe = exe.substr(s + 1);
        for (auto& c : exe) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    CloseHandle(p);
    Info i;
    if (!parse_window_title(exe, utf8(wt, n), i)) return TRUE;
    if (i.app == "Spotify") {
        if (!e->spotify.found || i.hasMeta) e->spotify = i;
    } else if (!e->youtube.found) {
        e->youtube = i;
    }
    return TRUE;
}
} // namespace

Info poll() {
    Enum e;
    EnumWindows(on_window, reinterpret_cast<LPARAM>(&e));
    if (e.spotify.found && e.spotify.playing) return e.spotify;  // çalan Spotify önce
    if (e.youtube.found) return e.youtube;
    return e.spotify;
}

bool send(Cmd c, std::string& err) {
    WORD vk = 0;
    switch (c) {
    case Cmd::PlayPause: vk = VK_MEDIA_PLAY_PAUSE; break;
    case Cmd::Next: vk = VK_MEDIA_NEXT_TRACK; break;
    case Cmd::Prev: vk = VK_MEDIA_PREV_TRACK; break;
    case Cmd::VolUp: vk = VK_VOLUME_UP; break;
    case Cmd::VolDown: vk = VK_VOLUME_DOWN; break;
    }
    INPUT in[2] = {};
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = vk;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    if (SendInput(2, in, sizeof(INPUT)) != 2) return err = "medya tusu gonderilemedi", false;
    return true;
}
#elif defined(__APPLE__)
Info poll() {
    Info i;
    bool ok = false;
    for (const char* app : {"Spotify", "Music"}) {
        const std::string cmd = std::string("osascript -e 'if application \"") + app + "\" is running then tell application \"" + app +
                                "\" to return (player state as string) & tab & (artist of current track) & tab & (name of current track)' 2>/dev/null";
        const std::string out = run(cmd.c_str(), ok);
        if (ok && parse_osascript(out, app, i) && i.playing) return i;
    }
    return i;
}
bool send(Cmd c, std::string& err) {
    const Info i = poll();
    const std::string app = i.found ? i.app : "Spotify";
    const char* verb = c == Cmd::PlayPause ? "playpause" : c == Cmd::Next ? "next track" : c == Cmd::Prev ? "previous track"
                     : c == Cmd::VolUp ? "set sound volume to (sound volume + 6)" : "set sound volume to (sound volume - 6)";
    bool ok = false;
    run(("osascript -e 'tell application \"" + app + "\" to " + verb + "' 2>/dev/null").c_str(), ok);
    if (!ok) err = app + " yonetilemedi";
    return ok;
}
#else
Info poll() {
    Info i;
    if (!have("playerctl")) return i;
    bool ok = false;
    const std::string out =
        run("playerctl metadata --format '{{status}}\t{{playerName}}\t{{artist}}\t{{title}}' 2>/dev/null", ok);
    if (ok) parse_playerctl(out, i);
    return i;
}
bool send(Cmd c, std::string& err) {
    bool ok = false;
    if (have("playerctl")) {
        const char* cmd = c == Cmd::PlayPause ? "playerctl play-pause" : c == Cmd::Next ? "playerctl next"
                        : c == Cmd::Prev ? "playerctl previous" : c == Cmd::VolUp ? "playerctl volume 0.06+" : "playerctl volume 0.06-";
        run((std::string(cmd) + " >/dev/null 2>&1").c_str(), ok);
    } else {
        // playerctl yoksa: ilk MPRIS oyuncusuna dbus-send (ses düzeyi desteklenmez).
        const std::string names = run("dbus-send --session --print-reply --dest=org.freedesktop.DBus /org/freedesktop/DBus "
                                      "org.freedesktop.DBus.ListNames 2>/dev/null",
                                      ok);
        const std::size_t a = names.find("org.mpris.MediaPlayer2.");
        if (a == std::string::npos) return err = "calan bir medya oynaticisi yok (playerctl kurmak bilgileri de gosterir)", false;
        const std::size_t e = names.find('"', a);
        const std::string dest = names.substr(a, e - a);
        for (char ch : dest)
            if (!(std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-')) return err = "gecersiz oyuncu adi", false;
        const char* m = c == Cmd::PlayPause ? "PlayPause" : c == Cmd::Next ? "Next" : c == Cmd::Prev ? "Previous" : nullptr;
        if (!m) return err = "ses duzeyi icin playerctl gerekli", false;
        run(("dbus-send --session --type=method_call --dest=" + dest + " /org/mpris/MediaPlayer2 org.mpris.MediaPlayer2.Player." + m +
             " >/dev/null 2>&1")
                .c_str(),
            ok);
    }
    if (!ok) err = "medya komutu gonderilemedi";
    return ok;
}
#endif

void Watcher::start() {
    if (th_.joinable()) return;
    quit_ = false;
    th_ = std::thread([this] { loop(); });
}

void Watcher::stop() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        quit_ = true;
        cv_.notify_all();
    }
    if (th_.joinable()) th_.join();
}

Info Watcher::info() const {
    std::lock_guard<std::mutex> lk(mu_);
    return info_;
}

std::string Watcher::last_error() const {
    std::lock_guard<std::mutex> lk(mu_);
    return err_;
}

void Watcher::command(Cmd c) {
    std::lock_guard<std::mutex> lk(mu_);
    if (q_.size() < 16) q_.push_back(c);
    cv_.notify_all();
}

void Watcher::loop() {
    std::unique_lock<std::mutex> lk(mu_);
    while (!quit_) {
        std::vector<Cmd> q;
        q.swap(q_);
        lk.unlock();
        std::string err;
        for (Cmd c : q) send(c, err);
        if (!q.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(250));  // çalar başlığı güncellesin
        const Info i = poll();
        lk.lock();
        info_ = i;
        if (!q.empty()) err_ = err;
        cv_.wait_for(lk, std::chrono::seconds(2), [&] { return quit_ || !q_.empty(); });
    }
}

} // namespace hl::media
