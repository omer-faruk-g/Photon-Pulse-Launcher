// extras_test.cpp — v7.4: dünya yöneticisi (level.dat NBT, yedek -> geri yükleme, çöp, kopya), ekran görüntüsü listesi,
// Discord IPC çerçevesi ve (Linux/macOS) sahte Discord soketine el sıkışma + SET_ACTIVITY. Ağ ve pencere yok.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <thread>

#include "discord_rpc.h"
#include "json.h"
#include "worlds.h"
#include "zipread.h"

#ifndef _WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}
static void put(const fs::path& p, const std::string& s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream(p, std::ios::binary) << s;
}
static std::string get(const fs::path& p) {
    std::string s;
    read_text(p, s);
    return s;
}
// NBT yazıcı yardımcıları
static std::string u16(std::size_t n) { return std::string{static_cast<char>(n >> 8), static_cast<char>(n & 0xff)}; }
static std::string name(const std::string& s) { return u16(s.size()) + s; }
static std::string be(std::uint64_t v, int n) {
    std::string o;
    for (int i = n - 1; i >= 0; --i) o += static_cast<char>(v >> (8 * i) & 0xff);
    return o;
}
static std::string level_nbt(const std::string& lvl, long long last, int mode, bool hc, const std::string& ver) {
    std::string data;
    data += std::string(1, 9) + name("ServerBrands") + std::string(1, 8) + be(1, 4) + name("fabric");  // atlanan liste
    data += std::string(1, 8) + name("LevelName") + name(lvl);
    data += std::string(1, 4) + name("LastPlayed") + be(static_cast<std::uint64_t>(last), 8);
    data += std::string(1, 3) + name("GameType") + be(static_cast<std::uint64_t>(mode), 4);
    data += std::string(1, 1) + name("hardcore") + std::string(1, hc ? 1 : 0);
    data += std::string(1, 10) + name("Version") + std::string(1, 8) + name("Name") + name(ver) + std::string(1, 3) + name("Id") + be(4325, 4) + std::string(1, 0);
    data += std::string(1, 7) + name("Bytes") + be(3, 4) + "abc";
    std::string root = std::string(1, 10) + name("") + std::string(1, 10) + name("Data") + data + std::string(1, 0) + std::string(1, 0);
    return root;
}
// gzip, deflate "stored" bloklarıyla (stb_image yalnızca açar; sıkıştırma gerekmez)
static std::string gzip_stored(const std::string& raw) {
    std::string o = {'\x1f', '\x8b', 8, 0, 0, 0, 0, 0, 0, 3};
    std::size_t i = 0;
    do {
        const std::size_t n = std::min<std::size_t>(65535, raw.size() - i);
        const bool last = i + n >= raw.size();
        o += static_cast<char>(last ? 1 : 0);
        o += static_cast<char>(n & 0xff), o += static_cast<char>(n >> 8);
        o += static_cast<char>(~n & 0xff), o += static_cast<char>((~n >> 8) & 0xff);
        o += raw.substr(i, n);
        i += n;
    } while (i < raw.size());
    o += std::string(4, '\0');  // CRC (stb denetlemez)
    for (int k = 0; k < 4; ++k) o += static_cast<char>(raw.size() >> (8 * k) & 0xff);
    return o;
}

int main() {
    const fs::path root = fs::temp_directory_path() / "ppl_extras_test";
    std::error_code ec;
    fs::remove_all(root, ec);

    // ---- level.dat ----
    WorldInfo w;
    check(level_dat_parse(gzip_stored(level_nbt("Benim Dünyam", 1765000000123LL, 1, true, "1.21.4")), w) && w.name == "Benim Dünyam" &&
              w.lastPlayed == 1765000000123LL && w.gameType == 1 && w.hardcore && w.version == "1.21.4",
          "level.dat (gzip + NBT): ad, son oynama, mod, hardcore, sürüm");
    WorldInfo raw;
    check(level_dat_parse(level_nbt("Ham", 5, 0, false, "1.8.9"), raw) && raw.name == "Ham", "sıkıştırmasız level.dat");
    WorldInfo bad;
    check(!level_dat_parse(std::string("\x1f\x8b\x08\x00garbage", 11), bad), "bozuk level.dat reddedilir");
    std::string trunc = level_nbt("X", 1, 0, false, "1");
    trunc.resize(trunc.size() / 2);
    check(!level_dat_parse(trunc, bad), "yarım NBT reddedilir (taşma yok)");

    // ---- dünya listesi, yedek, geri yükleme, çöp, kopya ----
    const fs::path game = root / "game";
    put(game / "saves" / "eski" / "level.dat", gzip_stored(level_nbt("Eski", 1000, 0, false, "1.20.1")));
    put(game / "saves" / "yeni" / "level.dat", gzip_stored(level_nbt("Yeni", 2000, 0, false, "1.21.4")));
    put(game / "saves" / "yeni" / "region" / "r.0.0.mca", std::string(5000, 'R'));
    put(game / "saves" / "yeni" / "session.lock", "L");
    put(game / "saves" / "bos" / "x.txt", "level.dat yok");
    auto list = worlds_list(game);
    check(list.size() == 2 && list[0].name == "Yeni" && list[1].name == "Eski" && list[0].bytes >= 5000, "dünyalar: son oynanan üstte, boyut");
    fs::path zip;
    std::string err;
    check(world_backup(list[0], root / "backups", "PvP", zip, err) && fs::exists(zip) && zip.filename().string().rfind("PvP-yeni-", 0) == 0,
          "yedek zip'i yazıldı");
    std::string folder;
    check(world_restore(zip, game / "saves", folder, err) && folder == "yeni (2)" &&
              get(game / "saves" / "yeni (2)" / "region" / "r.0.0.mca") == std::string(5000, 'R') &&
              !fs::exists(game / "saves" / "yeni (2)" / "session.lock"),
          "geri yükleme: yeni klasöre açılır, üzerine yazmaz, session.lock yedeklenmez");
    check(world_backups(root / "backups").size() == 1, "yedek listesi");
    fs::path moved;
    check(world_trash(game, list[1], moved, err) && !fs::exists(game / "saves" / "eski") && fs::exists(moved / "level.dat"),
          "çöpe taşı: kalıcı silme yok");
    check(world_copy(list[0], root / "diger" / "saves", folder, err) && fs::exists(root / "diger" / "saves" / "yeni" / "level.dat") &&
              !fs::exists(root / "diger" / "saves" / "yeni" / "session.lock"),
          "başka kategoriye kopya");
    // Kötü yedek: yol aşımı
    {
        const fs::path evil = root / "evil.zip";
        // zip_write mrpack.cpp'de; burada elle değil, ZipReader'ın reddettiğini görmek için ad doğrudan denetlenir
        check(!zip_safe_name("../../x/level.dat") && !zip_safe_name("w/../../x"), "geri yüklemede ../ adları reddedilir");
        (void)evil;
    }

    // ---- ekran görüntüleri ----
    put(game / "screenshots" / "2026-12-01_10.00.00.png", "a");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    put(game / "screenshots" / "2026-12-02_10.00.00.png", "b");
    put(game / "screenshots" / "not.txt", "x");
    put(root / "g2" / "screenshots" / "x.png", "c");
    const auto shots = screenshots_list({game, root / "g2"});
    check(shots.size() == 3, "ekran görüntüleri: iki klasör, png dışı atlandı");

    // ---- Discord ----
    const std::string f = discord_frame(1, "{}");
    check(f.size() == 10 && f[0] == 1 && f[4] == 2 && f.substr(8) == "{}", "Discord çerçevesi (küçük uçlu op + uzunluk)");
    Json j;
    check(json_parse(discord_activity_json(42, "Minecraft 1.21.4 | fabric", "Kategori: PvP", 1700000000, "n1"), j) &&
              j["cmd"].str() == "SET_ACTIVITY" && j["args"]["pid"].num() == 42 && j["args"]["activity"]["details"].str() == "Minecraft 1.21.4 | fabric" &&
              j["args"]["activity"]["timestamps"]["start"].num() == 1700000000,
          "SET_ACTIVITY gövdesi geçerli JSON");
    check(json_parse(discord_clear_json(1, "n"), j) && !j["args"].has("activity"), "durumu temizleme gövdesi");
#ifndef _WIN32
    {
        const fs::path run = root / "run";
        fs::create_directories(run, ec);
        setenv("XDG_RUNTIME_DIR", run.c_str(), 1);
        const std::string sp = (run / "discord-ipc-0").string();
        int srv = socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::snprintf(a.sun_path, sizeof(a.sun_path), "%s", sp.c_str());
        const bool bound = bind(srv, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0 && listen(srv, 1) == 0;
        std::string hello, act;
        std::thread fake([&] {
            int c = accept(srv, nullptr, nullptr);
            if (c < 0) return;
            auto rd = [&](std::string& out) {
                char h[8];
                if (recv(c, h, 8, MSG_WAITALL) != 8) return false;
                std::uint32_t n = 0;
                for (int i = 0; i < 4; ++i) n |= static_cast<std::uint32_t>(static_cast<unsigned char>(h[4 + i])) << (8 * i);
                out.assign(n, '\0');
                return recv(c, &out[0], n, MSG_WAITALL) == static_cast<ssize_t>(n);
            };
            const std::string ready = discord_frame(1, "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\"}");
            if (rd(hello)) send(c, ready.data(), ready.size(), 0);
            if (rd(act)) send(c, ready.data(), ready.size(), 0);
            std::string bye;
            rd(bye);
            close(c);
        });
        DiscordRpc rpc;
        rpc.start("123456789012345678");
        rpc.set("Minecraft 1.21.4 | fabric", "Kategori: PvP", 1700000000);
        for (int i = 0; i < 100 && act.empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        rpc.stop();
        fake.join();
        close(srv);
        check(bound && hello.find("\"client_id\":\"123456789012345678\"") != std::string::npos, "Discord el sıkışması (sahte soket)");
        check(act.find("\"SET_ACTIVITY\"") != std::string::npos && act.find("Kategori: PvP") != std::string::npos, "Discord SET_ACTIVITY iletildi");
        DiscordRpc off;
        off.start("abc");  // sayısal olmayan kimlik: başlamaz
        check(!off.connected(), "geçersiz uygulama kimliğiyle kapalı kalır");
    }
#endif
    fs::remove_all(root, ec);
    std::printf("extras: %s (%d hata)\n", g_fail == 0 ? "tum testler gecti" : "BASARISIZ", g_fail);
    return g_fail == 0 ? 0 : 1;
}
