// datadir_test.cpp — v6.1: üretilen dosyaların veri klasörü kararı ve eski dosyaların taşınması.
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

#include "platform.h"

using namespace hl;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("HATA %s:%d %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static std::map<std::string, std::string> g_env;
static std::string fake_env(const char* n) {
    auto it = g_env.find(n);
    return it == g_env.end() ? std::string() : it->second;
}

int main() {
    std::error_code ec;
    const fs::path base = fs::temp_directory_path() / "ppl_datadir_test";
    fs::remove_all(base, ec);
    const fs::path exe = base / "Masaustu";
    fs::create_directories(exe);

    // Windows: LOCALAPPDATA, yoksa APPDATA, ikisi de yoksa exe klasörü
    g_env = {{"LOCALAPPDATA", "C:/Users/x/AppData/Local"}, {"APPDATA", "C:/Users/x/AppData/Roaming"}};
    CHECK(data_dir_for(exe, true, fake_env) == P("C:/Users/x/AppData/Local") / "PhotonPulse" / "Launcher");
    g_env = {{"APPDATA", "C:/Users/x/AppData/Roaming"}};
    CHECK(data_dir_for(exe, true, fake_env) == P("C:/Users/x/AppData/Roaming") / "PhotonPulse" / "Launcher");
    g_env = {};
    CHECK(data_dir_for(exe, true, fake_env) == exe);

    // Linux: XDG_STATE_HOME (mutlak yol), yoksa ~/.local/state
#ifndef _WIN32  // "/home/x/.st" Windows'ta mutlak yol sayılmaz (sürücü harfi yok): bu dal yalnızca Linux'ta anlamlı
    g_env = {{"XDG_STATE_HOME", "/home/x/.st"}, {"HOME", "/home/x"}};
    CHECK(data_dir_for(exe, false, fake_env) == P("/home/x/.st") / "photonpulse-launcher");
#endif
    g_env = {{"XDG_STATE_HOME", "goreli"}, {"HOME", "/home/x"}};
    CHECK(data_dir_for(exe, false, fake_env) == P("/home/x") / ".local" / "state" / "photonpulse-launcher");

    // Taşınabilir kurulum ve PPL_DATA_DIR önceliği
    write_text(exe / "portable.txt", "");
    g_env = {{"LOCALAPPDATA", "C:/L"}};
    CHECK(data_dir_for(exe, true, fake_env) == exe / "ppl-veri");
    g_env = {{"PPL_DATA_DIR", U(base / "ozel")}, {"LOCALAPPDATA", "C:/L"}};
    CHECK(data_dir_for(exe, true, fake_env) == base / "ozel");

    // Taşıma: gerçek data_dir() PPL_DATA_DIR ile test klasörüne yönlendirilir; exe yanındaki eski dosyalar taşınır,
    // launcher.json yerinde kalır.
    const fs::path dd = base / "veri";
#ifdef _WIN32
    _putenv_s("PPL_DATA_DIR", U(dd).c_str());
#else
    setenv("PPL_DATA_DIR", U(dd).c_str(), 1);
#endif
    CHECK(data_dir() == dd);
    CHECK(fs::is_directory(dd));
    CHECK(data_file("gfx-probe.json") == dd / "gfx-probe.json");
    const fs::path realExe = exe_dir();
    // exe_dir() burada test ikilisinin klasörü: oraya sahte eski dosyalar koyup taşıyoruz
    write_text(realExe / "gfx-probe.json", "{\"status\":0}\n");
    write_text(realExe / "gfx-probe.log", "eski\n");
    write_text(realExe / "gfx-probe.json.tmp", "x");
    CHECK(migrate_generated_files() >= 2);
    CHECK(!fs::exists(realExe / "gfx-probe.json"));
    CHECK(!fs::exists(realExe / "gfx-probe.log"));
    CHECK(!fs::exists(realExe / "gfx-probe.json.tmp"));
    std::string t;
    CHECK(read_text(dd / "gfx-probe.json", t) && t == "{\"status\":0}\n");
    CHECK(migrate_generated_files() == 0);  // ikinci kez: taşınacak bir şey yok

    fs::remove_all(base, ec);
    if (g_fail) return 1;
    std::printf("datadir_test: tum testler gecti\n");
    return 0;
}
