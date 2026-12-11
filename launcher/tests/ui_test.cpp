// ui_test.cpp — v3.6 birim testleri (pencere/GL yok):
//  1) Emojisiz arayüz: T("...") metinlerinde (i18n_strings.inc) ve launcher kaynaklarında emoji/piktogram yok.
//  2) GameWatch (v3.3): oyun kapanınca running() düşer, çıkış kodu bildirilir ve wake() çağrılır (çizim bununla uyanır).
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "gamewatch.h"
#include "platform.h"

namespace {

int g_fail = 0;
void check(bool ok, const std::string& what) {
    if (!ok) ++g_fail, std::printf("HATA: %s\n", what.c_str());
}

// UTF-8 çöz; geçersiz bayt -> 0xFFFD.
std::vector<char32_t> decode(const std::string& s) {
    std::vector<char32_t> out;
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!n || i + n > s.size()) {
            out.push_back(0xFFFD), ++i;
            continue;
        }
        char32_t cp = n == 1 ? c : c & (0x7F >> n);
        for (int k = 1; k < n; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        out.push_back(cp), i += n;
    }
    return out;
}

// Emoji, piktogram ve süs sembolleri (ok, yıldız, onay işareti, dingbat, renk seçicileri, emoji birleştiriciler).
bool is_pictograph(char32_t c) {
    return (c >= 0x2190 && c <= 0x21FF) || (c >= 0x2300 && c <= 0x23FF) || (c >= 0x2460 && c <= 0x27BF) ||
           (c >= 0x2900 && c <= 0x2BFF) || (c >= 0x1F000 && c <= 0x1FAFF) || c == 0xFE0F || c == 0x200D ||
           (c >= 0x1F1E6 && c <= 0x1F1FF);
}

std::string read_all(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void scan_text(const std::string& name, const std::string& text) {
    int line = 1;
    for (char32_t c : decode(text)) {
        if (c == '\n') ++line;
        if (is_pictograph(c)) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "U+%04X", static_cast<unsigned>(c));
            check(false, name + ":" + std::to_string(line) + " emoji/sembol " + buf);
        }
    }
}

void test_no_emoji() {
    static const char* kStrings[] = {
#include "i18n_strings.inc"
    };
    check(sizeof(kStrings) / sizeof(kStrings[0]) > 100, "T() metin tablosu beklenenden küçük");
    for (const char* s : kStrings) scan_text(std::string("T(\"") + s + "\")", s);
    int files = 0;
    std::error_code ec;
    for (const auto& e : hl::fs::directory_iterator(LAUNCHER_SRC, ec)) {
        const auto ext = e.path().extension().string();
        if (ext != ".cpp" && ext != ".h") continue;
        scan_text(e.path().filename().string(), read_all(e.path().string()));
        ++files;
    }
    check(files > 20, "kaynak klasörü okunamadı: " LAUNCHER_SRC);
}

// v3.3 GameWatch (çökme doktoruyla ortak): running() sayacı ve wake() olmadan v3.6 çizim duraklatması çalışmaz.
void test_gamewatch() {
#ifdef _WIN32
    const std::vector<std::string> ok = {"cmd.exe", "/c", "ping -n 2 127.0.0.1 >nul"};
    const std::vector<std::string> bad = {"cmd.exe", "/c", "exit 3"};
#else
    const std::vector<std::string> ok = {"/bin/sh", "-c", "sleep 0.4"};
    const std::vector<std::string> bad = {"/bin/sh", "-c", "exit 3"};
#endif
    const hl::fs::path log = hl::fs::temp_directory_path() / "ppl_ui_test.log";
    for (int round = 0; round < 2; ++round) {
        std::string err;
        hl::ProcHandle h = 0;
        const long pid = hl::spawn_detached(round ? bad : ok, hl::fs::temp_directory_path(), log, err, false, &h);
        check(pid > 0, "süreç başlatılamadı: " + err);
        if (pid <= 0) return;
        hl::GameWatch w;
        std::atomic<int> wakes{0};
        w.wake = [&] { ++wakes; };
        hl::GameExit info;
        info.pid = pid;
        w.start(h, info);
        if (!round) check(w.running() == 1, "oyun açıkken running() 1 değil");
        std::vector<hl::GameExit> done;
        for (int i = 0; i < 300 && done.empty(); ++i) {  // en fazla 6 s
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            done = w.poll();
        }
        check(done.size() == 1, "çıkış bildirilmedi");
        check(wakes.load() == 1, "wake() bir kez çağrılmadı (" + std::to_string(wakes.load()) + ")");
        check(w.running() == 0, "oyun kapandı ama running() 0 değil");
        if (!done.empty()) check(done[0].waited && done[0].exitCode == (round ? 3 : 0), "çıkış kodu " + std::to_string(done[0].exitCode));
        check(w.poll().empty(), "çıkış iki kez bildirildi");
    }
}

} // namespace

int main() {
    test_no_emoji();
    test_gamewatch();
    std::printf(g_fail ? "ui_test: %d hata\n" : "ui_test: tum testler gecti (%d hata)\n", g_fail);
    return g_fail ? 1 : 0;
}
