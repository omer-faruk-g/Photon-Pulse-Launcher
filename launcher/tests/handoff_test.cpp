// handoff_test.cpp — v7.7 Dünya Devri: QR adresi, kod, gerçek sunucu (127.0.0.1) ile gönderme/alma, yanlış kod,
// bozuk özet ve aynı dünyanın eski kopyasının yedeklenip yerine konması.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <cstdio>
#include <fstream>
#include <string>
#include <thread>

#include "handoff.h"
#include "sha256.h"
#include "sockutil.h"
#include "worlds.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what.c_str());
    if (!ok) ++g_fail;
}

static void make_world(const fs::path& saves, const std::string& folder, const std::string& marker) {
    std::error_code ec;
    fs::create_directories(saves / folder / "region", ec);
    std::ofstream(saves / folder / "level.dat", std::ios::binary) << "level-" << marker;
    std::ofstream(saves / folder / "region" / "r.0.0.mca", std::ios::binary) << std::string(70000, 'x') << marker;
}

static std::string read_all(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static HandoffServer::State wait_state(HandoffServer& s, HandoffServer::State not_this, int ms = 3000) {
    for (int i = 0; i < ms / 20; ++i) {
        if (s.status().state != not_this) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return s.status().state;
}

int main() {
    // 1) Kod ve QR adresi.
    const std::string t = handoff_new_token(), t2 = handoff_new_token();
    check(t.size() == 26 && t != t2 && t.find_first_of("IO01") == std::string::npos, "kod: 26 karakter, karismayan harfler, her seferinde farkli");
    check(handoff_token_eq(t, t) && !handoff_token_eq(t, t2) && !handoff_token_eq("", ""), "kod: sabit zamanli karsilastirma");
    check(handoff_pretty_token("ABCDEFGH").substr(0, 9) == "ABCD-EFGH", "kod: elle yazma bicimi");
    HandoffOffer o;
    o.mode = "send", o.host = "192.168.1.5", o.port = 47123, o.token = t, o.version = "1.21.7", o.name = "Benim Dünyam & co";
    const std::string url = handoff_url(o);
    HandoffOffer back;
    check(handoff_parse_url(url, back) && back.host == o.host && back.port == o.port && back.token == t && back.name == o.name &&
              back.version == "1.21.7" && back.mode == "send",
          "qr: adres gidip gelir (" + url + ")");
    HandoffOffer x;
    check(!handoff_parse_url("ppl://devir?m=send&h=8.8.8.8&p=47123&t=" + t, x), "qr: internet adresi reddedilir (yalniz yerel ag)");
    check(!handoff_parse_url("ppl://devir?m=send&h=192.168.1.5&p=80&t=" + t, x) &&
              !handoff_parse_url("ppl://devir?m=hack&h=192.168.1.5&p=47123&t=" + t, x) &&
              !handoff_parse_url("ppl://devir?m=send&h=192.168.1.5&p=47123&t=kisa", x) &&
              !handoff_parse_url("https://evil/?m=send", x) && !handoff_parse_url("ppl://devir?m=send&h=192.168.1.5&p=47123&t=" + t + "&n=%zz", x),
          "qr: gecersiz port / mod / kod / sema / kodlama reddedilir");

    std::error_code ec;
    const fs::path root = fs::temp_directory_path() / "ppl_handoff_test";
    fs::remove_all(root, ec);
    const fs::path pcGame = root / "pc" / "game", pcSaves = pcGame / "saves", backups = root / "pc" / "backups", tmp = root / "tmp";
    make_world(pcSaves, "Survival1", "pc-eski");

    // 2) PC -> telefon: zip indirilir, özet tutar.
    WorldInfo w;
    for (const WorldInfo& i : worlds_list(pcGame, false))
        if (i.folder == "Survival1") w = i;
    fs::path zip;
    std::string err;
    check(world_backup(w, root / "out", "devir", zip, err), "gonder: dunya zip'lenir " + err);
    HandoffServer srv;
    HandoffOffer send;
    send.mode = "send", send.host = "127.0.0.1", send.name = "Survival1", send.version = "1.21.7";
    check(srv.start(send, zip, {}, {}, tmp, err, false, 30) && send.port > 0, "gonder: sunucu acilir");
    const std::string base = "http://127.0.0.1:" + std::to_string(send.port);
    PlainHttp bad = http_plain("GET", base + "/ppl/devir/world.zip?t=" + handoff_new_token(), {}, "", 3000);
    check(bad.status == 403, "gonder: yanlis kod 403");
    PlainHttp info = http_plain("GET", base + "/ppl/devir/info", {"X-PPL-Token: " + send.token}, "", 3000);
    check(info.status == 200 && info.body.find("\"Survival1\"") != std::string::npos && info.body.find(send.sha256) != std::string::npos,
          "gonder: bilgi (ad, surum, ozet) " + info.body);
    PlainHttp got = http_plain("GET", base + "/ppl/devir/world.zip?t=" + send.token, {}, "", 10000);
    Sha256 h;
    h.update(got.body.data(), got.body.size());
    check(got.status == 200 && static_cast<long long>(got.body.size()) == send.bytes && h.hex() == send.sha256, "gonder: zip eksiksiz ve ozet tutar");
    check(wait_state(srv, HandoffServer::State::Transferring) == HandoffServer::State::Done, "gonder: ilk basarili aktarimda devir biter");
    srv.stop();
    PlainHttp after = http_plain("GET", base + "/ppl/devir/info?t=" + send.token, {}, "", 1500);
    check(after.status != 200, "gonder: bittikten sonra sunucu kapali");

    // 3) Telefon -> PC: aynı dünyanın yeni hâli gelir; eski kopya yedeklenir, çöpe gider, yenisi aynı klasöre açılır.
    const fs::path phone = root / "phone" / "saves";
    make_world(phone, "Survival1", "telefon-yeni");
    WorldInfo pw;
    for (const WorldInfo& i : worlds_list(phone.parent_path(), false))
        if (i.folder == "Survival1") pw = i;
    fs::path pzip;
    check(world_backup(pw, root / "phoneout", "devir", pzip, err), "al: telefon dunyasi zip'lenir");
    const std::string body = read_all(pzip), sha = sha256_file(pzip);
    HandoffServer rcv;
    HandoffOffer recv;
    recv.mode = "receive", recv.host = "127.0.0.1", recv.version = "1.21.7";
    check(rcv.start(recv, {}, pcSaves, backups, tmp, err, false, 30), "al: sunucu acilir");
    const std::string rb = "http://127.0.0.1:" + std::to_string(recv.port) + "/ppl/devir/world.zip?t=" + recv.token;
    PlainHttp wrong = http_plain("PUT", rb, {"X-PPL-Sha256: " + std::string(64, 'a'), "Content-Length: " + std::to_string(body.size())}, body, 10000);
    check(wrong.status == 400 && rcv.status().state == HandoffServer::State::Waiting, "al: ozet tutmayan yukleme reddedilir, sunucu bekler");
    PlainHttp put = http_plain("PUT", rb, {"X-PPL-Sha256: " + sha, "Content-Length: " + std::to_string(body.size())}, body, 10000);
    check(put.status == 200 && put.body.find("\"Survival1\"") != std::string::npos, "al: yukleme kabul " + put.body);
    check(wait_state(rcv, HandoffServer::State::Transferring) == HandoffServer::State::Done, "al: devir biter");
    rcv.stop();
    check(read_all(pcSaves / "Survival1" / "level.dat") == "level-telefon-yeni", "al: dunya kaldigi yerden (telefondaki hali) PC'de");
    check(!world_backups(backups).empty() && fs::exists(pcGame / ".ppl_trash"), "al: eski PC kopyasi yedeklendi ve cope tasindi");
    check(!fs::exists(pcSaves / "Survival1 (2)"), "al: ikinci kopya kalmadi");

    // 4) Yeni (PC'de olmayan) dünya: olduğu gibi eklenir.
    make_world(phone, "Yaratici", "yeni");
    WorldInfo yw;
    for (const WorldInfo& i : worlds_list(phone.parent_path(), false))
        if (i.folder == "Yaratici") yw = i;
    fs::path yzip;
    world_backup(yw, root / "phoneout", "devir", yzip, err);
    std::string folder, replaced;
    check(handoff_import(yzip, pcSaves, backups, folder, replaced, err) && folder == "Yaratici" && replaced.empty(),
          "al: yeni dunya eklenir, yedek gerekmez");

    fs::remove_all(root, ec);
    std::printf("%s (%d hata)\n", g_fail ? "handoff: HATA" : "handoff: tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
}
