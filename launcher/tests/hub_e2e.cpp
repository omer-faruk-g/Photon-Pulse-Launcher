// hub_e2e.cpp — v3.4 uçtan uca: launcher'ın gerçek HttpHub istemcisi ile yerel PPL Hub sunucusu (server/).
// Çalıştırma: node server/src/server.js (PORT=18080 PPL_DATA=/tmp/x.json) ve ardından hub_e2e http://127.0.0.1:18080
// İki cihaz (Ali, Ayşe) davet koduyla, bir cihaz (Can) PhotonChat koduyla arkadaş olur; dünya duyurusu yalnızca arkadaşlara görünür.
#include <cstdio>
#include <string>

#include "accounts.h"
#include "friends.h"
#include "invite.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what, const std::string& err = "") {
    std::printf("%s %s%s%s\n", ok ? "OK  " : "HATA", what, ok || err.empty() ? "" : " -> ", ok ? "" : err.c_str());
    if (!ok) ++g_fail;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("kullanim: hub_e2e <http://127.0.0.1:port>\n");
        return 2;
    }
    const std::string url = argv[1];
    auto ali = make_friend_hub(url, {"fip_" + random_hex(8), random_hex(32), "Ali", {}});
    const std::string ayseId = "fip_" + random_hex(8), ayseSecret = random_hex(32);
    auto ayse = make_friend_hub(url, {ayseId, ayseSecret, "Ayse", {"54321"}});
    auto can = make_friend_hub(url, {"fip_" + random_hex(8), random_hex(32), "Can", {}});
    std::string err;

    // Davet kodu: Ali oluşturur, Ayşe kullanır -> iki taraf arkadaş.
    const std::string code = invite_generate();
    check(ali->invite_create(invite_hash(code), 3600, err), "davet kodu ozeti kaydedilir", err);
    Friend f;
    check(!ali->invite_redeem(code, f, err), "kendi kodunu kullanamaz");
    check(ayse->invite_redeem(code, f, err) && f.name == "Ali", "Ayse kodu kullanir, Ali'yi ekler", err);
    check(!can->invite_redeem(code, f, err) && err.find("süresi dolmuş") != std::string::npos, "kod tek kullanimlik (410)", err);
    std::vector<Friend> list;
    check(ali->new_friends(list, err) && list.size() == 1 && list[0].name == "Ayse", "Ali'nin listesinde Ayse otomatik var", err);

    // PhotonChat: Can, Ayşe'nin PhotonChat koduna istek gönderir, Ayşe onaylar.
    check(!can->send_request("99999@https://x", err), "bilinmeyen PhotonChat kodu 404");
    check(can->send_request("54321@https://photon.example", err), "PhotonChat koduna istek gider", err);
    std::vector<FriendRequest> reqs;
    check(ayse->requests(reqs, err) && reqs.size() == 1 && reqs[0].fromName == "Can", "Ayse gelen istegi gorur", err);
    check(!reqs.empty() && ayse->respond(reqs[0].id, true, f, err) && f.name == "Can", "Ayse onaylar", err);
    check(can->new_friends(list, err) && list.size() == 1 && list[0].name == "Ayse", "Can'in listesinde Ayse var", err);

    // Dünya duyurusu: Ali paylaşır; Ayşe görür, Can (Ali'nin arkadaşı değil) görmez.
    SharedWorld w;
    w.address = "85.100.20.30:51234";
    w.mc = "1.21.7";
    w.motd = "Ali - Dunya";
    check(ali->publish_world(w, err), "Ali dunyasini duyurur", err);
    std::vector<SharedWorld> ws;
    check(ayse->friend_worlds(ws, err) && ws.size() == 1 && ws[0].address == w.address && ws[0].ownerName == "Ali",
          "Ayse Ali'nin dunyasini gorur", err);
    check(can->friend_worlds(ws, err) && ws.empty(), "arkadas olmayan dunyayi gormez", err);
    check(ali->publish_world(SharedWorld{}, err) && ayse->friend_worlds(ws, err) && ws.empty(), "duyuru kaldirilir", err);

    // Kimlik: aynı cihaz kimliği başka anahtarla kaydolamaz.
    auto fake = make_friend_hub(url, {ayseId, random_hex(32), "Sahte", {}});
    check(!fake->requests(reqs, err) && err.find("başka bir anahtarla") != std::string::npos, "cihaz kimligi calinamaz (409)", err);

    check(ali->remove_friend(ayseId, err) && ali->new_friends(list, err) && list.empty(), "arkadaslik kaldirilir", err);

    std::printf(g_fail ? "\n%d test basarisiz\n" : "\nTum testler gecti\n", g_fail);
    return g_fail ? 1 : 0;
}
