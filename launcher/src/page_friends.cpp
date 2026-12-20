// page_friends.cpp — v3.4 Arkadaşlar sekmesi: 18 haneli davet kodu, PhotonChat isteği, arkadaş listesi ve "Katıl",
// modsuz LAN dünyası paylaşımı (UPnP / NAT-PMP). Sunucu çağrıları Social::q (sıralı arka plan kuyruğu) içinde.
#include <chrono>

#include "app.h"

#include "invite.h"

namespace hl {
using namespace hl::ui;
namespace {

constexpr int    kInviteTtl = 24 * 3600;  // davet kodu ömrü
// v3.6: launcher oyun sırasında çizim yapmadan uyanıp social_tick'i çalıştırır; ImGui::GetTime yalnızca çizilen
// karelerde ilerlediği için yoklama zamanı tekdüze saatle ölçülür.
double social_now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
constexpr double kPollEvery = 30.0;       // arkadaş sunucusu yoklaması (sn); yalnızca sunucu ayarlıysa

char g_code[64], g_pcAddr[256], g_manual[64], g_hub[256], g_join[96];
bool g_manualOn = false;

HubIdentity identity(const App& a) {
    HubIdentity id{a.accs.deviceFip, a.accs.deviceSecret, a.cfg.username, {}};
    for (const Account& x : a.accs.list)
        if (x.type == AccType::PhotonChat && !x.pcCode.empty()) id.pcCodes.push_back(x.pcCode);
    return id;
}

// Hub, adres ya da oyuncu adı değişince yeniden oluşturulur (eski görevler kendi kopyasını tutar).
std::shared_ptr<FriendHub> hub(App& a) {
    Social& s = a.social;
    if (!s.hub || s.hubUrl != a.cfg.friendHub || s.hubName != a.cfg.username || s.hubCodes != identity(a).pcCodes) {
        s.hub = std::shared_ptr<FriendHub>(make_friend_hub(a.cfg.friendHub, identity(a)));
        s.hubUrl = a.cfg.friendHub;
        s.hubName = a.cfg.username;
        s.hubCodes = identity(a).pcCodes;
    }
    return s.hub;
}

void set_err(App& a, const std::string& e) {
    a.social.err = e;
    a.social.info.clear();
    a.add(e);
}
void set_info(App& a, const std::string& m) {
    a.social.info = m;
    a.social.err.clear();
    a.add(m);
}

void add_friends(App& a, const std::vector<Friend>& list) {
    bool changed = false;
    for (const auto& f : list)
        if (friend_upsert(a.accs, f)) {
            changed = true;
            a.add("Arkadaş eklendi: " + f.name);
        }
    if (changed) a.save_accounts();
}

void poll_now(App& a) {
    Social& s = a.social;
    s.lastPoll = social_now();
    auto h = hub(a);
    if (!h->configured()) return;
    s.q.post([h, &a]() -> BgQueue::Done {
        std::vector<FriendRequest> reqs;
        std::vector<Friend>        fr;
        std::vector<SharedWorld>   ws;
        std::string e1, e2, e3;
        const bool okR = h->requests(reqs, e1), okF = h->new_friends(fr, e2), okW = h->friend_worlds(ws, e3);
        return [&a, reqs, fr, ws, okR, okF, okW, e1] {
            if (okR) a.social.requests = reqs;
            if (okF) add_friends(a, fr);
            if (okW) a.social.worlds = ws;
            if (!okR && !e1.empty() && a.social.err != e1) a.social.err = e1;  // günlüğe her 30 sn yazılmasın
        };
    });
}

void create_invite(App& a) {
    const std::string code = invite_generate();
    if (code.empty()) return set_err(a, "Güvenli rastgele sayı üretilemedi; kod oluşturulmadı");
    OwnInvite v{code, unix_now() + kInviteTtl};
    a.accs.invites.push_back(v);
    a.save_accounts();
    ImGui::SetClipboardText(invite_format(code).c_str());
    auto h = hub(a);
    if (!h->configured()) return set_info(a, "Davet kodu oluşturuldu ve panoya kopyalandı. Arkadaş sunucusu ayarlı olmadığı için karşı taraf henüz kullanamaz.");
    a.social.q.post([h, &a, hash = invite_hash(code)]() -> BgQueue::Done {
        std::string err;
        const bool ok = h->invite_create(hash, kInviteTtl, err);
        return [&a, ok, err] {
            if (ok) set_info(a, "Davet kodu oluşturuldu ve panoya kopyalandı (24 saat, tek kullanımlık).");
            else set_err(a, "Davet kodu sunucuya kaydedilemedi: " + err);
        };
    });
}

void revoke_invite(App& a, const std::string& code) {
    a.accs.invites.erase(std::remove_if(a.accs.invites.begin(), a.accs.invites.end(),
                                        [&](const OwnInvite& v) { return v.code == code; }),
                         a.accs.invites.end());
    a.save_accounts();
    auto h = hub(a);
    if (h->configured())
        a.social.q.post([h, hash = invite_hash(code)]() -> BgQueue::Done {
            std::string err;
            h->invite_revoke(hash, err);
            return {};
        });
}

void redeem(App& a, const std::string& input) {
    std::string code;
    if (!invite_parse(input, code)) return set_err(a, "Davet kodu 18 karakter olmalı (harf ve rakam; tireler yok sayılır)");
    for (const auto& v : a.accs.invites)
        if (v.code == code) return set_err(a, "Bu kod senin oluşturduğun kod; arkadaşına gönder");
    auto h = hub(a);
    a.social.q.post([h, &a, code]() -> BgQueue::Done {
        Friend f;
        std::string err;
        const bool ok = h->invite_redeem(code, f, err);
        return [&a, ok, f, err] {
            if (!ok) return set_err(a, "Davet kodu kullanılamadı: " + err);
            add_friends(a, {f});
            g_code[0] = 0;
            set_info(a, "Arkadaş eklendi: " + f.name + " (iki tarafa da eklendi)");
        };
    });
}

void card_add(App& a) {
    Social& s = a.social;
    card_begin("##ekle", T("Arkadaş Ekle"),
               T("Davet kodu tek kullanımlıktır ve 24 saat geçerlidir. Kod girildiğinde iki taraf da birbirinin listesine otomatik eklenir."));
    if (invites_prune(a.accs, unix_now())) a.save_accounts();

    row(T("Davet kodu oluştur"));
    if (accent_button(T("Yeni Davet Kodu"), ImVec2(180, 0))) create_invite(a);
    for (const OwnInvite& v : std::vector<OwnInvite>(a.accs.invites)) {
        ImGui::PushID(v.code.c_str());
        row("");
        ImGui::PushFont(g_font.semi);
        ImGui::TextUnformatted(invite_format(v.code).c_str());
        ImGui::PopFont();
        ImGui::SameLine(0, 14);
        if (ImGui::SmallButton(T("Kodu Kopyala"))) {
            ImGui::SetClipboardText(invite_format(v.code).c_str());
            set_info(a, "Davet kodu panoya kopyalandı");
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(T("İptal"))) revoke_invite(a, v.code);
        ImGui::SameLine();
        const long left = static_cast<long>((v.expires - unix_now()) / 3600);
        ImGui::TextDisabled(T("%ld saat kaldı"), left < 0 ? 0L : left);
        ImGui::PopID();
    }

    row(T("Davet kodu ile ekle"));
    ImGui::SetNextItemWidth(240);
    ImGui::InputTextWithHint("##kod", "Ab3xYz-Q9kLmN-7pRsTu", g_code, sizeof(g_code));
    ImGui::SameLine();
    ImGui::BeginDisabled(s.q.busy());
    if (ImGui::Button(T("Ekle##kod"))) redeem(a, g_code);
    ImGui::SameLine();
    if (ImGui::Button(T("Panodan Yapıştır & Ekle"))) {
        const char* clip = ImGui::GetClipboardText();
        std::snprintf(g_code, sizeof(g_code), "%s", clip ? clip : "");
        redeem(a, g_code);
    }
    ImGui::EndDisabled();

    row(T("PhotonChat adresi"));
    ImGui::SetNextItemWidth(240);
    ImGui::InputTextWithHint("##pc", "12345@sunucu", g_pcAddr, sizeof(g_pcAddr));
    ImGui::SameLine();
    ImGui::BeginDisabled(s.q.busy() || !g_pcAddr[0]);
    if (ImGui::Button(T("İstek Gönder"))) {
        auto h = hub(a);
        s.q.post([h, &a, addr = std::string(g_pcAddr)]() -> BgQueue::Done {
            std::string err;
            const bool ok = h->send_request(addr, err);
            return [&a, ok, err, addr] {
                if (!ok) return set_err(a, "Arkadaşlık isteği gönderilemedi: " + err);
                g_pcAddr[0] = 0;
                set_info(a, "Arkadaşlık isteği gönderildi: " + addr);
            };
        });
    }
    ImGui::EndDisabled();
    if (!s.err.empty()) ImGui::TextColored(kWarn, "%s", s.err.c_str());
    else if (!s.info.empty()) ImGui::TextColored(kOk, "%s", s.info.c_str());
    card_end();
}

void card_requests(App& a) {
    Social& s = a.social;
    if (s.requests.empty()) return;
    card_begin("##istek", T("Gelen İstekler"));
    for (const FriendRequest& r : std::vector<FriendRequest>(s.requests)) {
        ImGui::PushID(r.id.c_str());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(r.fromName.empty() ? r.fromId.c_str() : r.fromName.c_str());
        ImGui::SameLine(kLabelW);
        for (int accept = 1; accept >= 0; --accept) {
            if (ImGui::Button(accept ? T("Onayla") : T("Reddet"))) {
                auto h = hub(a);
                s.requests.erase(std::remove_if(s.requests.begin(), s.requests.end(),
                                                [&](const FriendRequest& x) { return x.id == r.id; }),
                                 s.requests.end());
                s.q.post([h, &a, r, accept]() -> BgQueue::Done {
                    Friend f;
                    std::string err;
                    const bool ok = h->respond(r.id, accept != 0, f, err);
                    return [&a, ok, f, err, accept] {
                        if (!ok) return set_err(a, "İstek yanıtlanamadı: " + err);
                        if (accept) add_friends(a, {f});
                    };
                });
            }
            ImGui::SameLine();
        }
        ImGui::NewLine();
        ImGui::PopID();
    }
    card_end();
}

const SharedWorld* world_of(const App& a, const std::string& friendId) {
    for (const auto& w : a.social.worlds)
        if (w.ownerId == friendId) return &w;
    return nullptr;
}

void join(App& a, const std::string& address, const std::string& mc) {
    std::string code;
    if (relay_code_parse(address, code)) return relay_join(a, code);  // v7.8 "ppl:KOD" ya da yapıştırılan davet kodu
    if (!valid_join_address(address)) return set_err(a, "Geçersiz sunucu adresi: " + address);
    if (!mc.empty() && version_cmp(mc, kMinMc) < 0) {
        ImGui::SetClipboardText(address.c_str());
        return set_err(a, "Bu dünya " + mc + " sürümünde; PPL 1.21.4 öncesini kuramıyor. Adres panoya kopyalandı: o sürümü açan bir launcher'da Çok Oyunculu > Doğrudan Bağlan.");
    }
    if (!mc.empty()) {
        const std::string want = mc == kHomeMc ? "" : mc;
        if (want != a.cfg.selMc) {
            a.cfg.selMc = want;
            a.cfg.autoVersion = false;  // arkadaşın sürümü seçili kalsın
            config_save(a.cfg);
            a.add("Sürüm dünyaya göre seçildi: " + mc);
        }
    }
    a.joinAddr = address;
    a.play();
}

void card_friends(App& a) {
    card_begin("##liste", T("Arkadaşlar"),
               T("Arkadaş listesi yalnızca bu bilgisayarda, şifreli accounts.bin içinde saklanır."));
    if (a.accs.friends.empty()) muted_wrapped(T("Henüz arkadaş yok. Bir davet kodu oluştur ya da arkadaşının kodunu gir."));
    std::string removeId;
    if (!a.accs.friends.empty() &&
        ImGui::BeginTable("##ark", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupColumn(T("Ad"), ImGuiTableColumnFlags_WidthStretch, 1.f);
        ImGui::TableSetupColumn(T("Dünya"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("##islem", ImGuiTableColumnFlags_WidthFixed, 250.f);
        ImGui::TableHeadersRow();
        for (const Friend& f : a.accs.friends) {
            ImGui::PushID(f.id.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(f.name.c_str());
            ImGui::TableNextColumn();
            const SharedWorld* w = world_of(a, f.id);
            if (w) ImGui::TextColored(kOk, "%s  (%s)", w->motd.empty() ? w->address.c_str() : w->motd.c_str(), w->mc.c_str());
            else ImGui::TextDisabled("%s", T("Paylaşılan dünya yok"));
            ImGui::TableNextColumn();
            if (w) {
                ImGui::BeginDisabled(a.job.busy());
                if (accent_button(T("Katıl"), ImVec2(80, 0))) join(a, w->address, w->mc);
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button(T("Adresi Kopyala"))) ImGui::SetClipboardText(w->address.c_str());
                ImGui::SameLine();
            }
            if (ImGui::Button(T("Kaldır"))) removeId = f.id;
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!removeId.empty()) {
        friend_erase(a.accs, removeId);
        a.save_accounts();
        auto h = hub(a);
        if (h->configured())
            a.social.q.post([h, removeId]() -> BgQueue::Done {
                std::string err;
                h->remove_friend(removeId, err);
                return {};
            });
    }
    card_end();
}

// v7.8: her zaman görünen katılma kartı. Davet kodu (PPL Röle) ya da düz adres kabul eder.
void card_join(App& a) {
    Social& s = a.social;
    card_begin("##katil", T("Arkadaşının Dünyasına Katıl"),
               T("Arkadaşının gönderdiği PPL davet kodunu (PPL-XXXX-XXXX-XXXX-XXXX) ya da sunucu adresini yapıştır. Oyun açılır ve doğrudan dünyaya bağlanır."));
    row(T("Kod ya da adres"));
    ImGui::SetNextItemWidth(300);
    const bool enter = ImGui::InputTextWithHint("##katil", "PPL-XXXX-XXXX-XXXX-XXXX", g_join, sizeof(g_join),
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    ImGui::BeginDisabled(a.job.busy() || !g_join[0] || s.guestJoining);
    if (accent_button(T("Katıl##adres"), ImVec2(90, 0)) || (enter && g_join[0] && !s.guestJoining)) join(a, g_join, "");
    ImGui::EndDisabled();
    if (s.guestJoining) ImGui::TextUnformatted(T("Davet kodu PPL Röle'de denetleniyor..."));
    if (s.guest.active()) {
        ImGui::TextColored(kOk, "%s", T("PPL Röle bağlantısı açık"));
        hint((Ts("Oyun bu kapıdan bağlanır: 127.0.0.1:") + std::to_string(s.guest.port()) + "  (" +
              relay_code_format(s.guest.code()) + ")").c_str());
        const std::string ge = s.guest.last_error();
        if (!ge.empty()) ImGui::TextColored(kWarn, "%s", ge.c_str());
        if (ImGui::Button(T("Röle Bağlantısını Kapat"))) s.guest.stop();
    }
    if (!s.err.empty()) ImGui::TextColored(kWarn, "%s", s.err.c_str());
    muted_wrapped(T("Davet kodları yalnızca PPL'de çalışır. Arkadaşın ile aynı Minecraft sürümünü seçmelisin."));
    card_end();
}

const char* fail_text(MapFail f) {
    switch (f) {
    case MapFail::Cgnat:
        return T("İnternet sağlayıcın CGNAT kullanıyor (ya da modem başka bir modemin arkasında). Bu bağlantıda dünya internete açılamaz. Sağlayıcından statik/genel IP isteyebilirsin.");
    case MapFail::NoGateway:
        return T("Modemde UPnP kapalı ya da desteklenmiyor. Modem arayüzünden UPnP'yi aç ya da portu elle yönlendirip aşağıya dış adresi yaz.");
    case MapFail::Refused:
        return T("Modem port yönlendirmeyi reddetti. Portu modem arayüzünden elle yönlendirip aşağıya dış adresi yazabilirsin.");
    default: return "";
    }
}

void card_share(App& a) {
    Social& s = a.social;
    card_begin("##lan", T("LAN Dünyası Paylaş"),
               T("Oyunda Duraklat > Yerel Ağda Paylaş ile dünyayı aç, launcher onu otomatik bulur. Mod gerekmez, 1.8 ve sonrası tüm sürümlerde çalışır."));
    if (!s.watchErr.empty()) ImGui::TextColored(kWarn, "%s", s.watchErr.c_str());
    const ShareStatus st = s.share.status();
    std::vector<LanWorld> mine;
    for (const auto& w : s.watch.worlds())
        if (w.local) mine.push_back(w);

    if (st.state == ShareState::Idle || st.state == ShareState::Failed) {
        if (mine.empty()) muted_wrapped(T("Bu bilgisayarda açık bir LAN dünyası bulunamadı."));
        for (const LanWorld& w : mine) {
            ImGui::PushID(w.port);
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%s  (%s %d)", w.motd.c_str(), T("port"), w.port);
            ImGui::SameLine(0, 16);
            if (accent_button(T("İnternette Paylaş"), ImVec2(170, 0))) s.share.share_relay(w, relay_url(a));
            ImGui::SameLine();
            if (ImGui::Button(T("Doğrudan (UPnP)"))) s.share.share(w, g_manualOn ? g_manual : "");
            ImGui::PopID();
        }
        if (!mine.empty())
            hint(T("İnternette Paylaş: PPL Röle ile davet kodu verir, modem ayarı gerekmez ve IP adresin gizli kalır. Doğrudan (UPnP): modemde port açar, gecikme biraz daha düşüktür ama CGNAT arkasında çalışmaz."));
        ImGui::Checkbox(T("Portu modemde elle yönlendirdim"), &g_manualOn);
        if (g_manualOn) {
            row(T("Dış adres"));
            ImGui::SetNextItemWidth(240);
            ImGui::InputTextWithHint("##dis", "85.100.20.30:25565", g_manual, sizeof(g_manual));
        }
        if (st.state == ShareState::Failed) {
            if (!st.relay) ImGui::TextColored(kWarn, "%s", fail_text(st.fail));
            if (!st.relay && st.fail != MapFail::None)
                muted_wrapped(T("Modem ayarıyla uğraşmadan paylaşmak için İnternette Paylaş'ı (PPL Röle) kullan."));
            if (st.relay) ImGui::TextColored(kWarn, "%s", T("PPL Röle ile paylaşılamadı."));
            muted_wrapped(st.err.c_str());
        } else if (!st.err.empty()) {
            muted_wrapped(st.err.c_str());
        }
    } else if (st.state == ShareState::Opening) {
        ImGui::TextUnformatted(st.relay ? T("PPL Röle'ye bağlanılıyor...") : T("Modemde port açılıyor (UPnP / NAT-PMP)..."));
    } else if (st.relay) {
        const std::string code = relay_code_format(st.relayCode);
        ImGui::TextColored(kOk, "%s", T("Dünya internete açık (PPL Röle)"));
        row(T("Davet kodu"));
        ImGui::PushFont(g_font.semi);
        ImGui::TextUnformatted(code.c_str());
        ImGui::PopFont();
        ImGui::SameLine(0, 14);
        if (ImGui::Button(T("Davet Kodunu Kopyala"))) {
            ImGui::SetClipboardText(code.c_str());
            set_info(a, "Davet kodu panoya kopyalandı: " + code);
        }
        ImGui::SameLine();
        if (ImGui::Button(T("Paylaşımı Durdur"))) s.share.stop();
        ImGui::Text("%s %d", T("Bağlı arkadaş:"), st.relayGuests);
        hint(T("Arkadaşın kendi PPL'inde Arkadaşlar > Arkadaşının Dünyasına Katıl kutusuna bu kodu yapıştırır. Modem ayarı gerekmez, IP adresin kimseye gösterilmez."));
        muted_wrapped(T("Şifresiz hesapla açılan dünyaya kodu bilen herkes istediği adla girebilir. Kodu yalnızca güvendiğin kişilerle paylaş. Paylaşımı durdurunca kod geçersiz olur."));
        if (!hub(a)->configured()) muted_wrapped(T("Arkadaş sunucusu ayarlı olmadığı için arkadaşlara otomatik bildirilmiyor. Kodu kendin gönder."));
    } else {
        const std::string addr = st.map.address();
        ImGui::TextColored(kOk, "%s", T("Dünya internete açık"));
        row(T("Davet adresi"));
        ImGui::PushFont(g_font.semi);
        ImGui::TextUnformatted(addr.c_str());
        ImGui::PopFont();
        ImGui::SameLine(0, 14);
        if (ImGui::Button(T("Davet Adresini Kopyala"))) {
            ImGui::SetClipboardText(addr.c_str());
            set_info(a, "Davet adresi panoya kopyalandı: " + addr);
        }
        ImGui::SameLine();
        if (ImGui::Button(T("Paylaşımı Durdur"))) s.share.stop();
        hint(T("Başka bir launcher kullananlar bu adresi Çok Oyunculu > Doğrudan Bağlan'a yapıştırabilir. Aynı Minecraft sürümü gerekir."));
        ImGui::TextColored(kWarn, "%s", T("Bu adres bilgisayarının internet IP'sini içerir. Yalnızca güvendiğin kişilerle paylaş."));
        muted_wrapped(T("Şifresiz hesapla açılan dünyaya adresi bilen herkes istediği adla girebilir. Microsoft hesabıyla açılan dünyaya yalnızca Microsoft hesabı olanlar girebilir."));
        if (!st.err.empty()) ImGui::TextColored(kWarn, "%s", st.err.c_str());
        if (!hub(a)->configured()) muted_wrapped(T("Arkadaş sunucusu ayarlı olmadığı için arkadaşlara otomatik bildirilmiyor. Adresi kendin gönder."));
    }
    card_end();
}

void card_hub(App& a) {
    card_begin("##hub", T("Arkadaş sunucusu"),
               T("Arkadaşlık istekleri, davet kodları ve paylaşılan dünyaların bildirimi için gerekir. Yalnızca https:// adresleri kabul edilir."));
    if (!g_hub[0] && !a.cfg.friendHub.empty()) std::snprintf(g_hub, sizeof(g_hub), "%s", a.cfg.friendHub.c_str());
    row(T("Sunucu adresi"));
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::InputTextWithHint("##hubadr", "https://", g_hub, sizeof(g_hub));
    ImGui::SameLine();
    if (ImGui::Button(T("Kaydet##hub"))) {
        std::string u = g_hub;
        while (!u.empty() && (u.back() == '/' || u.back() == ' ')) u.pop_back();
        if (!u.empty() && u.rfind("https://", 0) != 0) {
            set_err(a, "Arkadaş sunucusu https:// ile başlamalı");
        } else {
            a.cfg.friendHub = u;
            a.add(config_save(a.cfg) ? "Arkadaş sunucusu kaydedildi" : "launcher.json yazılamadı");
            a.social.lastPoll = -1e9;
        }
    }
    hint((Ts("Cihaz kimliği: ") + a.accs.deviceFip).c_str());
    card_end();
}

} // namespace

std::shared_ptr<FriendHub> social_hub(App& a) { return hub(a); }

std::string relay_url(const App& a) { return a.cfg.relayUrl.empty() ? std::string(kRelayDefaultUrl) : a.cfg.relayUrl; }

void relay_join(App& a, const std::string& code) {
    Social& s = a.social;
    if (s.guestJoining || a.job.busy()) return;
    s.guestJoining = true;
    s.err.clear();
    const std::string url = relay_url(a);
    s.q.post([&a, url, code]() -> BgQueue::Done {
        int port = 0;
        std::string err;
        const bool ok = a.social.guest.start(url, code, port, err);
        return [&a, ok, port, err, code] {
            a.social.guestJoining = false;
            if (!ok) return set_err(a, err);
            a.social.err.clear();
            a.add("PPL Röle: " + relay_code_format(code) + " dünyasına bağlanılıyor");
            a.joinAddr = "127.0.0.1:" + std::to_string(port);
            a.play();
        };
    });
}

bool social_active(App& a) {
    const ShareState st = a.social.share.status().state;
    return !a.cfg.friendHub.empty() || a.social.q.busy() || st == ShareState::Opening || st == ShareState::Shared ||
           a.social.guest.active();
}

void social_tick(App& a) {
    Social& s = a.social;
    if (!s.inited) {
        s.inited = true;
        if (ensure_device_secret(a.accs)) a.save_accounts();
        std::string err;
        if (!s.watch.start(err)) s.watchErr = Ts("LAN dünyaları algılanamıyor: ") + err;
    }
    s.q.poll();
    // Paylaşım durumu değişti: onaylı arkadaşlara duyur ya da duyuruyu kaldır.
    const unsigned gen = s.share.generation();
    if (gen != s.publishedGen) {
        s.publishedGen = gen;
        const ShareStatus st = s.share.status();
        const bool on = st.state == ShareState::Shared;
        auto h = hub(a);
        if (h->configured() && (on || s.published)) {
            SharedWorld w;
            if (on) {
                w.address = st.invite();
                w.motd = st.world.motd;
                w.mc = a.cfg.selMc.empty() ? kHomeMc : a.cfg.selMc;
            }
            s.published = on;
            s.q.post([h, &a, w]() -> BgQueue::Done {
                std::string err;
                const bool ok = h->publish_world(w, err);
                return [&a, ok, err] {
                    if (!ok) a.add("Dünya arkadaşlara bildirilemedi: " + err);
                };
            });
        }
    }
    if (!a.cfg.friendHub.empty() && !s.q.busy() && social_now() - s.lastPoll > kPollEvery) poll_now(a);
}

void social_stop(App& a) {
    Social& s = a.social;
    const bool wasShared = s.share.status().state == ShareState::Shared;
    s.share.stop();
    s.guest.stop();
    s.watch.stop();
    if (wasShared && s.published && !a.cfg.friendHub.empty()) {  // kapanışta duyuruyu kaldır (bekleyerek, kısa)
        std::string err;
        make_friend_hub(a.cfg.friendHub, identity(a))->publish_world(SharedWorld{}, err);
    }
}

void page_friends(App& a) {
    page_header(T("Arkadaşlar"), T("Davet kodu ya da PhotonChat ile arkadaş ekle, LAN dünyanı modsuz paylaş."));
    friends_body(a);
}

// v6.3: LAN ve Fair-Play sayfası da aynı kartları başlıksız kullanır (page_lan.cpp).
void friends_body(App& a) {
    if (a.accsBroken)
        ImGui::TextColored(kWarn, "%s", T("Hesap dosyası açılamadı, arkadaş listesi kaydedilmeyecek."));
    card_share(a);
    card_join(a);
    // v7.4: arkadaş sunucusu yayında değilken boş davet/istek kartları gösterilmez. LAN paylaşımı sunucusuz çalışır.
    if (a.cfg.friendHub.empty()) {
        card_begin("##yakinda", T("Arkadaş listesi yakında"),
                   T("Davet kodları ve arkadaşlık istekleri PPL arkadaş sunucusu yayına girince açılacak. LAN dünyanı paylaşmak şimdiden çalışıyor (üstteki kart)."));
        muted_wrapped(T("Arkadaşına dünyanı açmak için: oyunda Durdur > LAN'a Aç, sonra burada İnternette Paylaş. Arkadaşın kendi PPL'inde davet kodunu yapıştırıp katılır."));
        card_end();
        if (!a.accs.friends.empty()) card_friends(a);  // eski sürümlerde eklenmiş arkadaşlar
        if (ImGui::CollapsingHeader(T("Gelişmiş: kendi arkadaş sunucum var"))) card_hub(a);
        return;
    }
    card_requests(a);
    card_friends(a);
    card_add(a);
    card_hub(a);
}

} // namespace hl
