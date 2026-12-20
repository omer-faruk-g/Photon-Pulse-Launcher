// social.h — v3.4 Arkadaşlar sekmesinin durumu (App::social). Mantık ve arayüz page_friends.cpp'de.
// İş parçacıkları: LanWatcher (UDP dinleme), LanShare (port eşlemesi yenileme), BgQueue (arkadaş sunucusu çağrıları).
// Hiçbiri oyun sürecine girmez; hepsi beklerken uyur. Arayüz çizimi oyun sırasında zaten duraklatılır.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "bgqueue.h"
#include "friends.h"
#include "lanshare.h"
#include "lanwatch.h"
#include "relay.h"

namespace hl {

struct Social {
    LanWatcher watch;
    LanShare   share{watch};
    RelayGuest guest;  // v7.8: davet koduyla katılırken 127.0.0.1'deki yerel kapı (relay.h)
    bool       guestJoining = false;
    BgQueue    q;
    std::shared_ptr<FriendHub> hub;   // yalnızca q iş parçacığında kullanılır
    std::string hubUrl, hubName;      // hub oluşturulurken kullanılan adres ve ad (değişince yeniden oluşturulur)
    std::vector<std::string> hubCodes;

    std::vector<FriendRequest> requests;
    std::vector<SharedWorld>   worlds;  // arkadaşların paylaştığı dünyalar
    std::string err, info;
    std::string watchErr;
    double      lastPoll = -1e9;
    unsigned    publishedGen = 0;  // LanShare::generation() son duyurusu
    bool        published = false;
    bool        inited = false;
};

} // namespace hl
