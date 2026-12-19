// spotify_test.cpp — v7.6 Spotify Connect testleri.
// Kullanım: spotify_test [sahte_sunucu_portu]
//   Port verilmezse yalnızca saf ayrıştırıcılar/istek kurucu denenir (ağ yok).
//   Port verilirse (tools/spotify_fake_server.py <port>) tarayıcı girişi (PKCE + 127.0.0.1 geri dönüşü), belirteç yenileme,
//   401 sonrası yeniden deneme, oynat/aktar/sonraki/ses/karıştır/tekrar/konum, Premium hatası, şifreli saklama uçtan uca.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>

#include "net.h"
#include "spotify.h"
#include "vault.h"

using namespace hl::spotify;
namespace fs = std::filesystem;

static int g_fail = 0, g_ok = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (c) ++g_ok;                                                        \
        else {                                                                \
            ++g_fail;                                                         \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
        }                                                                     \
    } while (0)

static const char* kClient = "0123456789abcdef0123456789abcdef";

static void test_pure() {
    CHECK(client_id_ok(kClient));
    CHECK(client_id_ok("0123456789ABCDEF0123456789ABCDEF"));
    CHECK(!client_id_ok(""));
    CHECK(!client_id_ok("0123456789abcdef0123456789abcde"));
    CHECK(!client_id_ok("0123456789abcdef0123456789abcdeg"));
    CHECK(redirect_uri(43819) == "http://127.0.0.1:43819/callback");

    const std::string u = authorize_url(kClient, redirect_uri(43819), "CH", "ST");
    CHECK(u.rfind("https://accounts.spotify.com/authorize?", 0) == 0);
    CHECK(u.find("code_challenge_method=S256") != std::string::npos);
    CHECK(u.find("redirect_uri=http%3A%2F%2F127.0.0.1%3A43819%2Fcallback") != std::string::npos);
    CHECK(u.find("user-modify-playback-state") != std::string::npos);
    CHECK(u.find("localhost") == std::string::npos);
    CHECK(u.find("client_secret") == std::string::npos);

    // PKCE: Python hashlib ile hesaplanmış karşılık.
    CHECK(pkce_challenge_of("dBjftJeZ4CVP-mJ92K9PJ2KRFGdmP5lk8vkKkx8Z0ZU") == "blcf2bhgHJUmZy0iKw6PT4mpNcx9pzPqHuqfGbs3hI8");
    std::string code, err;
    CHECK(parse_callback("GET /callback?code=AbC%2D1&state=S1 HTTP/1.1", "S1", code, err) && code == "AbC-1");
    CHECK(!parse_callback("GET /callback?code=X&state=S2 HTTP/1.1", "S1", code, err) && err.find("state") != std::string::npos);
    CHECK(!parse_callback("GET /callback?code=X HTTP/1.1", "S1", code, err));
    CHECK(!parse_callback("GET /callback?code=X&state=S1 HTTP/1.1", "", code, err));
    CHECK(!parse_callback("GET /callback?error=access_denied&state=S1 HTTP/1.1", "S1", code, err) && err.find("izin") != std::string::npos);
    CHECK(!parse_callback("GET /?code=X&state=S1 HTTP/1.1", "S1", code, err));
    CHECK(!parse_callback("POST /callback?code=X&state=S1 HTTP/1.1", "S1", code, err));

    Tokens t;
    CHECK(parse_token(R"({"access_token":"A1","refresh_token":"R1","expires_in":3600})", 1000, t, err));
    CHECK(t.access == "A1" && t.refresh == "R1" && t.expiresAt == 4600);
    CHECK(parse_token(R"({"access_token":"A2","expires_in":3600})", 2000, t, err));
    CHECK(t.access == "A2" && t.refresh == "R1");  // yenilemede refresh yoksa eskisi kalır
    CHECK(!parse_token(R"({"error":"invalid_grant","error_description":"Refresh token revoked"})", 0, t, err));
    CHECK(err.find("yeniden bağlan") != std::string::npos);
    CHECK(!parse_token(R"({"error":"invalid_client"})", 0, t, err) && err.find("Client ID") != std::string::npos);
    CHECK(!parse_token("<html>", 0, t, err));

    std::string id;
    Tokens t2;
    CHECK(tokens_from_json(tokens_to_json(kClient, t), id, t2));
    CHECK(id == kClient && t2.refresh == "R1" && t2.access == "A2" && t2.expiresAt == t.expiresAt);
    CHECK(!tokens_from_json(R"({"clientId":"x","refresh":""})", id, t2));

    Player p;
    CHECK(parse_player("", p, err) && !p.has);
    const std::string body = R"({"device":{"id":"d1","is_active":true,"is_restricted":false,"name":"OYUN-PC","type":"Computer",
        "volume_percent":42,"supports_volume":true},"shuffle_state":true,"repeat_state":"track","progress_ms":5000,
        "is_playing":true,"currently_playing_type":"track","item":{"type":"track","name":"Şarkı","uri":"spotify:track:x",
        "duration_ms":3000,"artists":[{"name":"A"},{"name":"B"}],"album":{"name":"Albüm"}}})";
    CHECK(parse_player(body, p, err));
    CHECK(p.has && p.playing && p.shuffle && p.repeat == "track");
    CHECK(p.title == "Şarkı" && p.artist == "A, B" && p.album == "Albüm" && p.uri == "spotify:track:x");
    CHECK(p.durationMs == 3000 && p.progressMs == 3000);  // süreyi aşan konum kırpılır
    CHECK(p.device.name == "OYUN-PC" && p.device.volume == 42 && p.device.active && p.device.canVolume);
    CHECK(parse_player(R"({"is_playing":false,"repeat_state":"weird","currently_playing_type":"episode",
        "item":{"type":"episode","name":"Bölüm","duration_ms":10,"show":{"name":"Podcast"}},"device":{"volume_percent":null,"supports_volume":false}})",
                       p, err));
    CHECK(p.repeat == "off" && p.artist == "Podcast" && p.device.volume == -1 && !p.device.canVolume);
    CHECK(parse_player(R"({"is_playing":true,"currently_playing_type":"ad","item":null})", p, err) && p.title == "Reklam");
    CHECK(!parse_player("{bozuk", p, err));

    std::vector<Device> d;
    CHECK(parse_devices(R"({"devices":[{"id":"a","name":"PC","type":"Computer","is_active":true},{"id":null,"name":"Kimliksiz"},
        {"id":"b","name":"Hoparlör","type":"Speaker","is_restricted":true}]})", d, err));
    CHECK(d.size() == 2 && d[0].active && d[1].restricted && d[1].type == "Speaker");

    CHECK(api_error(403, R"({"error":{"status":403,"message":"Player command failed: Premium required","reason":"PREMIUM_REQUIRED"}})")
              .find("Premium") != std::string::npos);
    CHECK(api_error(404, R"({"error":{"status":404,"message":"No active device found","reason":"NO_ACTIVE_DEVICE"}})")
              .find("Etkin Spotify cihazı yok") != std::string::npos);
    CHECK(api_error(403, R"({"error":{"status":403,"message":"User not registered in the Developer Dashboard"}})")
              .find("User Management") != std::string::npos);
    CHECK(api_error(0, "").find("ulaşılamadı") != std::string::npos);
    CHECK(api_error(503, "").find("503") != std::string::npos);

    Player cur;
    Req r;
    CHECK(build_request({CmdKind::Toggle}, cur, r) && r.method == "PUT" && r.path == "/me/player/play");
    cur.has = cur.playing = true;
    CHECK(build_request({CmdKind::Toggle}, cur, r) && r.path == "/me/player/pause");
    CHECK(build_request({CmdKind::Next}, cur, r) && r.method == "POST" && r.path == "/me/player/next");
    CHECK(build_request({CmdKind::Prev}, cur, r) && r.path == "/me/player/previous");
    CHECK(!build_request({CmdKind::VolumeStep, 10}, cur, r));  // ses bilinmiyor
    cur.device.volume = 95;
    CHECK(build_request({CmdKind::VolumeStep, 10}, cur, r) && r.path == "/me/player/volume?volume_percent=100");
    CHECK(build_request({CmdKind::Volume, -5}, cur, r) && r.path == "/me/player/volume?volume_percent=0");
    CHECK(build_request({CmdKind::Seek, 1234}, cur, r) && r.path == "/me/player/seek?position_ms=1234");
    CHECK(build_request({CmdKind::Shuffle}, cur, r) && r.path == "/me/player/shuffle?state=true");
    cur.repeat = "off";
    CHECK(build_request({CmdKind::Repeat}, cur, r) && r.path == "/me/player/repeat?state=context");
    cur.repeat = "context";
    CHECK(build_request({CmdKind::Repeat}, cur, r) && r.path == "/me/player/repeat?state=track");
    cur.repeat = "track";
    CHECK(build_request({CmdKind::Repeat}, cur, r) && r.path == "/me/player/repeat?state=off");
    CHECK(build_request({CmdKind::Transfer, 0, "abc"}, cur, r) && r.method == "PUT" && r.path == "/me/player" &&
          r.body == R"({"device_ids":["abc"],"play":true})");
    CHECK(!build_request({CmdKind::Transfer, 0, "a\"b"}, cur, r));  // JSON enjeksiyonu
    CHECK(!build_request({CmdKind::Transfer, 0, ""}, cur, r));
    CHECK(!build_request({CmdKind::Refresh}, cur, r));

    Player a, b;
    a.uri = "spotify:track:1", b.uri = "spotify:track:2";
    CHECK(track_serial(a) != track_serial(b));
    b.uri = a.uri, b.device.name = "Başka";
    CHECK(track_serial(a) == track_serial(b));
}

static bool wait_for(Connect& c, const std::function<bool(const Status&)>& pred, int ms = 6000) {
    for (int i = 0; i < ms / 50; ++i) {
        if (pred(c.status())) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return false;
}

static void test_e2e(int port) {
    const std::string base = "http://127.0.0.1:" + std::to_string(port);
    set_endpoints_for_test(base, base + "/v1");
    CHECK(hl::http_get(base + "/reset").status == 200);
    const fs::path dir = fs::temp_directory_path() / ("ppl-spotify-test-" + std::to_string(port));
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    const fs::path store = dir / "spotify.bin";

    {
        Connect c;
        c.configure(store, kClient);
        CHECK(c.status().state == Status::LoggedOut);
        c.start();
        c.command({CmdKind::Toggle});  // girişsiz komut: hata, çökme yok
        CHECK(wait_for(c, [](const Status& s) { return !s.err.empty(); }));
        c.login();
        CHECK(wait_for(c, [](const Status& s) { return !s.authUrl.empty(); }));
        const std::string authUrl = c.status().authUrl;
        CHECK(authUrl.find(base + "/authorize?") == 0);
        // "Tarayıcı": Spotify'ın izin sayfası geri dönüş adresini verir, tarayıcı launcher'ın yerel sunucusuna gider.
        const hl::HttpResult r1 = hl::http_get(authUrl);
        CHECK(r1.status == 200 && r1.body.find("http://127.0.0.1:") == 0);
        // Önce yanlış bir istek (favicon) gelsin: dinleyici bozulmasın.
        const std::string cb = r1.body;
        const std::string host = cb.substr(0, cb.find("/callback"));
        hl::http_get(host + "/favicon.ico");
        const hl::HttpResult r2 = hl::http_get(cb);
        CHECK(r2.status == 200 && r2.body.find("Spotify") != std::string::npos);
        CHECK(wait_for(c, [](const Status& s) { return s.state == Status::Ready; }));
        CHECK(fs::exists(store));
        std::string plain, err;
        CHECK(hl::vault_read_file(store, plain, err) && plain.find("refresh") != std::string::npos);
        std::string raw;
        {
            FILE* f = std::fopen(store.string().c_str(), "rb");
            char buf[4096];
            std::size_t n = f ? std::fread(buf, 1, sizeof(buf), f) : 0;
            if (f) std::fclose(f);
            raw.assign(buf, n);
        }
        CHECK(raw.find("refresh") == std::string::npos);  // diskte düz metin yok

        c.set_mode(2);
        // Etkin cihaz yok: oynat -> 404 -> bilgisayara aktar + çal.
        c.command({CmdKind::Toggle});
        CHECK(wait_for(c, [](const Status& s) { return s.p.has && s.p.playing && s.p.title == "Ilk Sarki"; }));
        CHECK(c.status().p.device.name == "OYUN-PC" && c.status().p.device.volume == 50);
        CHECK(wait_for(c, [](const Status& s) { return s.devices.size() == 2; }));
        c.command({CmdKind::Next});
        CHECK(wait_for(c, [](const Status& s) { return s.p.title == "Ikinci Sarki" && s.p.artist == "PPL, Konuk"; }));
        c.command({CmdKind::VolumeStep, 10});
        CHECK(wait_for(c, [](const Status& s) { return s.p.device.volume == 60; }));
        c.command({CmdKind::Shuffle});
        c.command({CmdKind::Repeat});
        CHECK(wait_for(c, [](const Status& s) { return s.p.shuffle && s.p.repeat == "context"; }));
        c.command({CmdKind::Seek, 1500});
        CHECK(wait_for(c, [](const Status& s) { return s.p.progressMs == 1500; }));
        c.command({CmdKind::Toggle});
        CHECK(wait_for(c, [](const Status& s) { return s.p.has && !s.p.playing; }));
        // Premium gerektiren komut: anlaşılır hata.
        c.command({CmdKind::Seek, 66600});
        CHECK(wait_for(c, [](const Status& s) { return s.err.find("Premium") != std::string::npos; }));
        // Erişim belirteci erken düştü: 401 -> yenile -> aynı komut yeniden.
        hl::http_get(base + "/kill");
        c.command({CmdKind::Prev});
        CHECK(wait_for(c, [](const Status& s) { return s.p.title == "Ilk Sarki"; }));
        CHECK(hl::http_get(base + "/log").body.find("refresh") != std::string::npos);
        // Telefona aktar: ses desteklenmiyor.
        c.command({CmdKind::Transfer, 0, "tel1"});
        CHECK(wait_for(c, [](const Status& s) { return s.p.device.name == "Telefon" && s.p.device.volume == -1; }));
        c.stop();
    }
    {  // Kayıtlı giriş: launcher yeniden açılınca doğrudan hazır.
        Connect c;
        c.configure(store, kClient);
        CHECK(c.status().state == Status::Ready);
        c.set_mode(2);
        c.start();
        CHECK(wait_for(c, [](const Status& s) { return s.p.has && s.p.device.name == "Telefon"; }));
        c.logout();
        CHECK(wait_for(c, [](const Status& s) { return s.state == Status::LoggedOut; }));
        CHECK(!fs::exists(store));
        // İptal edilen giriş.
        c.login();
        CHECK(wait_for(c, [](const Status& s) { return !s.authUrl.empty(); }));
        c.cancel_login();
        CHECK(wait_for(c, [](const Status& s) { return s.state == Status::LoggedOut && !s.err.empty(); }));
        c.stop();
    }
    {  // Client ID değişti: eski giriş silinir.
        Connect c;
        std::string werr;
        hl::vault_write_file(store, tokens_to_json(kClient, Tokens{"a", "r", 0}), werr);
        c.configure(store, "fedcba9876543210fedcba9876543210");
        CHECK(c.status().state == Status::LoggedOut);
        CHECK(!fs::exists(store));
        c.configure(store, "");
        CHECK(c.status().state == Status::NoClient);
    }
    fs::remove_all(dir, ec);
}

int main(int argc, char** argv) {
    test_pure();
    if (argc > 1) test_e2e(std::atoi(argv[1]));
    std::printf("spotify_test: %d ok, %d fail\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
