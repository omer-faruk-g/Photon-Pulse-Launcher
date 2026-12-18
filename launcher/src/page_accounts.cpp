// page_accounts.cpp — Hesaplar sayfası: hesap listesi, 5 türde hesap ekleme (Şifresiz, Şifreli, Mail, Microsoft,
// PhotonChat) ve OYNA'daki şifre penceresi. Ağ işleri (Microsoft girişi, PhotonChat bağlantısı) App::job içinde.
#include "app.h"

namespace hl {
using namespace hl::ui;
namespace {

// Form durumu (yalnızca arayüz iş parçacığı).
int  g_type = 0;
char g_name[32], g_pass[64], g_pass2[64], g_email[128], g_client[64], g_pcAddr[256], g_pcCode[33], g_unlock[64];
std::string g_err, g_info, g_delete;
std::shared_ptr<MsDeviceCode> g_ms;  // Microsoft girişi sürerken gösterilen kod
bool g_msBrowser = false;  // v7.4 tek tık girişi sürüyor
int    g_pcStep = 0;                 // 0 adres, 1 doğrulama kodu, 2 hesap oluştur
PcLink g_pc;

// Tür adları (dil tablosuna girsin diye T("...") ile ayrı ayrı).
const char* type_label(AccType t) {
    switch (t) {
    case AccType::Password: return T("Şifreli");
    case AccType::Mail: return T("Mail");
    case AccType::Microsoft: return "Microsoft";
    case AccType::PhotonChat: return "PhotonChat";
    default: return T("Şifresiz");
    }
}

void clear_secret(char* buf, std::size_t n) {
    volatile char* p = buf;
    for (std::size_t i = 0; i < n; ++i) p[i] = 0;
}

void reset_form() {
    clear_secret(g_pass, sizeof(g_pass));
    clear_secret(g_pass2, sizeof(g_pass2));
    g_name[0] = g_email[0] = 0;
    g_err.clear();
}

std::string detail(const Account& x) {
    switch (x.type) {
    case AccType::Mail: return x.email;
    case AccType::Microsoft: return x.mcToken.empty() ? T("Yeniden giriş gerekli") : T("Microsoft oturumu");
    case AccType::PhotonChat: return Ts("Bağlı: ") + (x.pcOwnerName.empty() ? x.pcCode : x.pcOwnerName);
    case AccType::Password: return T("Yerel şifreli");
    default: return T("Çevrimdışı");
    }
}

Account& add_account(App& a, Account x) {
    x.id = random_hex(8);
    if (x.uuid.empty()) x.uuid = offline_uuid(x.name);
    a.accs.list.push_back(x);
    a.accs.active = x.id;
    if (x.locked()) a.unlocked.push_back(x.id);  // şifreyi az önce girdi
    a.save_accounts();
    a.sync_active_name();
    a.add(Ts("Hesap eklendi: ") + x.name + " (" + type_label(x.type) + ")");
    return a.accs.list.back();
}

void account_list(App& a) {
    card_begin("##hesaplar", T("Hesaplar"), T("Etkin hesap OYNA ile açılır. Şifreli ve Mail hesaplarında şifre her launcher oturumunda bir kez sorulur."));
    if (a.accsBroken)
        ImGui::TextColored(kWarn, "%s", T("Hesap dosyası açılamadı (başka bir Windows kullanıcısına ait ya da bozuk). Değişiklikler kaydedilmez."));
    if (ImGui::BeginTable("##hl", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupColumn(T("Ad"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(T("Tür"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn(T("Ayrıntı"), ImGuiTableColumnFlags_WidthStretch, 1.6f);
        ImGui::TableSetupColumn("##islem", ImGuiTableColumnFlags_WidthFixed, 200.f);
        ImGui::TableHeadersRow();
        std::string removeId;
        for (const Account& x : a.accs.list) {
            ImGui::PushID(x.id.c_str());
            const bool active = x.id == a.accs.active;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            if (active) ImGui::TextColored(kOk, "%s", x.name.c_str());
            else ImGui::TextUnformatted(x.name.c_str());
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(type_label(x.type));
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", detail(x).c_str());
            ImGui::TableNextColumn();
            if (g_delete == x.id) {
                if (ImGui::Button(T("Onayla##sil"), ImVec2(95, 0))) removeId = x.id;
                ImGui::SameLine();
                if (ImGui::Button(T("Vazgeç##sil"), ImVec2(95, 0))) g_delete.clear();
            } else {
                ImGui::BeginDisabled(active);
                if (ImGui::Button(active ? T("Etkin##sec") : T("Seç##sec"), ImVec2(95, 0))) a.select_account(x.id);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(a.accs.list.size() < 2 || a.job.busy());
                if (ImGui::Button(T("Sil##sil"), ImVec2(95, 0))) g_delete = x.id;
                ImGui::EndDisabled();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (!removeId.empty()) {
            auto& l = a.accs.list;
            for (auto it = l.begin(); it != l.end(); ++it)
                if (it->id == removeId) {
                    a.add(Ts("Hesap silindi: ") + it->name);
                    l.erase(it);
                    break;
                }
            if (!a.accs.find(a.accs.active) && !l.empty()) a.accs.active = l.front().id;
            g_delete.clear();
            a.save_accounts();
            a.sync_active_name();
        }
    }
    card_end();
}

bool name_row() {
    row(T("Oyuncu adı"));
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::InputText("##hadi", g_name, sizeof(g_name), ImGuiInputTextFlags_CharsNoBlank);
    const bool ok = valid_username(g_name);
    if (!ok && g_name[0]) hint(T("3-16 karakter: harf, rakam, alt çizgi"));
    return ok;
}

bool password_rows(bool twice) {
    row(T("Şifre"));
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::InputText("##sifre", g_pass, sizeof(g_pass), ImGuiInputTextFlags_Password);
    if (twice) {
        row(T("Şifre (tekrar)"));
        ImGui::SetNextItemWidth(kCtrlW);
        ImGui::InputText("##sifre2", g_pass2, sizeof(g_pass2), ImGuiInputTextFlags_Password);
    }
    const std::size_t n = std::strlen(g_pass);
    if (n > 0 && n < 6) hint(T("Şifre en az 6 karakter olmalı"));
    else if (twice && g_pass2[0] && std::strcmp(g_pass, g_pass2) != 0) hint(T("Şifreler aynı değil"));
    return n >= 6 && (!twice || std::strcmp(g_pass, g_pass2) == 0);
}

void form_local(App& a, AccType t) {
    bool ok = true;
    if (t == AccType::Mail) {
        row(T("E-posta"));
        ImGui::SetNextItemWidth(kCtrlW);
        ImGui::InputText("##eposta", g_email, sizeof(g_email), ImGuiInputTextFlags_CharsNoBlank);
        if (g_email[0] && !valid_email(g_email)) hint(T("Geçerli bir e-posta adresi yaz"));
        ok = valid_email(g_email);
    }
    ok = name_row() && ok;
    if (t != AccType::Offline) ok = password_rows(true) && ok;
    if (t == AccType::Mail) hint(T("E-posta yalnızca hesabı tanımak için saklanır, hiçbir yere gönderilmez."));
    if (t == AccType::Password) hint(T("Şifre yalnızca bu bilgisayarda, PBKDF2 özeti olarak şifreli dosyada saklanır."));
    row("");
    ImGui::BeginDisabled(!ok);
    if (accent_button(T("Hesabı ekle"), ImVec2(160, 0))) {
        Account x;
        x.type = t;
        x.name = g_name;
        x.email = t == AccType::Mail ? g_email : "";
        if (x.locked()) set_password(x, g_pass);
        add_account(a, x);
        reset_form();
    }
    ImGui::EndDisabled();
}

// Microsoft hesabı eklendi ya da yenilendi (aynı hesap: belirteçler güncellenir).
void ms_account_done(App& a, const Account& acc) {
    for (Account& x : a.accs.list)
        if (x.type == AccType::Microsoft && x.uuid == acc.uuid) {
            const std::string id = x.id;
            x = acc;
            x.id = id;
            a.accs.active = id;
            a.save_accounts();
            a.sync_active_name();
            a.add(Ts("Microsoft oturumu yenilendi: ") + x.name);
            return;
        }
    add_account(a, acc);
}

void ms_device_flow(App& a, const std::string& cid) {
    g_err.clear();
    auto dc = std::make_shared<MsDeviceCode>();
    auto err = std::make_shared<std::string>();
    a.job.start(T("Microsoft girişi"), [cid, dc, err](Job&) { return ms_device_start(cid, *dc, *err); },
                [&a, cid, dc, err](bool ok) {
                    if (!ok) return void(g_err = *err);
                    g_ms = dc;
                    if (!open_url(dc->verifyUrl)) a.add(Ts("Tarayıcı açılamadı: ") + dc->verifyUrl);
                    auto acc = std::make_shared<Account>();
                    a.job.start(T("Microsoft girişi"), [cid, dc, acc, err](Job& j) { return ms_device_finish(cid, *dc, *acc, j, *err); },
                                [&a, acc, err](bool ok2) {
                                    g_ms.reset();
                                    if (!ok2) return void(g_err = *err);
                                    ms_account_done(a, *acc);
                                });
                });
}

void form_microsoft(App& a) {
    const std::string cid = ms_client_id(a.cfg.msClientId);
    if (cid.empty()) {
        // Gömülü PPL kimliği olmayan derleme (kaynaktan kendin derlediysen): kendi Azure kimliğini yazabilirsin.
        muted_wrapped(T("Bu derlemede PPL'in Microsoft uygulama kimliği yok. Resmi PPL derlemelerinde Microsoft girişi tek tıktır. Kaynaktan derlediysen kendi Azure uygulama kimliğini (client ID) yazabilirsin."));
        row(T("Uygulama kimliği"));
        ImGui::SetNextItemWidth(kCtrlW - 110);
        ImGui::InputText("##msid", g_client, sizeof(g_client), ImGuiInputTextFlags_CharsNoBlank);
        ImGui::SameLine();
        const bool ok = std::strlen(g_client) == 36 && g_client[8] == '-' && g_client[13] == '-';
        ImGui::BeginDisabled(!ok);
        if (ImGui::Button(T("Kaydet##msid"), ImVec2(100, 0))) {
            a.cfg.msClientId = g_client;
            config_save(a.cfg);
            a.add(T("Microsoft uygulama kimliği kaydedildi"));
        }
        ImGui::EndDisabled();
        return;
    }
    if (g_ms && a.job.busy()) {
        muted_wrapped(T("Tarayıcıda açılan sayfaya bu kodu gir ve Microsoft hesabınla giriş yap:"));
        ImGui::PushFont(g_font.title);
        ImGui::TextUnformatted(g_ms->userCode.c_str());
        ImGui::PopFont();
        if (ImGui::Button(T("Kodu kopyala"), ImVec2(150, 0))) ImGui::SetClipboardText(g_ms->userCode.c_str());
        ImGui::SameLine();
        if (ImGui::Button(T("Sayfayı aç"), ImVec2(150, 0)) && !open_url(g_ms->verifyUrl))
            a.add(Ts("Tarayıcı açılamadı: ") + g_ms->verifyUrl);
        ImGui::SameLine();
        ImGui::TextDisabled("%s", g_ms->verifyUrl.c_str());
        return;
    }
    if (a.job.busy() && g_msBrowser) {
        muted_wrapped(T("Tarayıcıda Microsoft giriş sayfası açıldı. Giriş yapınca launcher kendiliğinden devam eder."));
        if (ImGui::Button(T("Vazgeç##msweb"), ImVec2(150, 0))) a.job.cancel = true;
        return;
    }
    muted_wrapped(T("Tek tık: tarayıcıda Microsoft hesabınla giriş yaparsın, launcher şifreni hiç görmez. Oyun satın alınmış bir Microsoft hesabı gerekir."));
    if (accent_button(T("Microsoft ile giriş yap"), ImVec2(240, 0)) && !a.job.busy()) {
        g_err.clear();
        g_msBrowser = true;
        auto acc = std::make_shared<Account>();
        auto err = std::make_shared<std::string>();
        a.job.start(T("Microsoft girişi"), [cid, acc, err](Job& j) { return ms_browser_login(cid, *acc, j, *err); },
                    [&a, acc, err](bool ok) {
                        g_msBrowser = false;
                        if (!ok) return void(g_err = *err);
                        ms_account_done(a, *acc);
                    });
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Kod ile giriş##msdev"), ImVec2(170, 0)) && !a.job.busy()) ms_device_flow(a, cid);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("Tarayıcı başka bir cihazdaysa: microsoft.com/link sayfasına kısa kodu girersin."));
}

void form_photonchat(App& a) {
    if (g_pcStep == 0) {
        muted_wrapped(T("PhotonChat uygulamasındaki 5 haneli kodunu yaz. Sunucun köprüde kayıtlı değilse KOD@https://sunucu biçimini kullan. Uygulama açık olmalı."));
        row(T("PhotonChat adresi"));
        ImGui::SetNextItemWidth(kCtrlW);
        ImGui::InputTextWithHint("##pcadr", "12345@https://...", g_pcAddr, sizeof(g_pcAddr), ImGuiInputTextFlags_CharsNoBlank);
        row("");
        ImGui::BeginDisabled(!g_pcAddr[0] || a.job.busy());
        if (accent_button(T("Bağlantı isteği gönder"), ImVec2(240, 0))) {
            g_err.clear();
            auto link = std::make_shared<PcLink>();
            auto err = std::make_shared<std::string>();
            a.job.start(T("PhotonChat bağlantısı"),
                        [addr = std::string(g_pcAddr), s = a.accs, link, err](Job&) { return pc_request(addr, s, *link, *err); },
                        [link, err](bool ok) {
                            if (!ok) return void(g_err = *err);
                            g_pc = *link;
                            g_pcStep = 1;
                            g_pcCode[0] = 0;
                        });
        }
        ImGui::EndDisabled();
        return;
    }
    if (g_pcStep == 1) {
        const std::string who = g_pc.ownerName.empty() ? g_pc.code : g_pc.ownerName;
        ImGui::TextWrapped("%s %s", T("İstek gönderildi:"), who.c_str());
        muted_wrapped(T("PhotonChat uygulamasında cihaz bağlantı isteğini onayla ve uygulamanın gösterdiği kodu buraya yaz. 3 yanlış denemede sunucu bu cihazı engeller."));
        row(T("Doğrulama kodu"));
        ImGui::SetNextItemWidth(kCtrlW - 110);
        ImGui::InputText("##pckod", g_pcCode, sizeof(g_pcCode), ImGuiInputTextFlags_CharsNoBlank);
        ImGui::SameLine();
        ImGui::BeginDisabled(!g_pcCode[0] || a.job.busy());
        if (ImGui::Button(T("Doğrula"), ImVec2(100, 0))) {
            g_err.clear();
            auto res = std::make_shared<std::pair<bool, int>>(false, 0);
            auto err = std::make_shared<std::string>();
            a.job.start(T("PhotonChat doğrulama"),
                        [l = g_pc, s = a.accs, code = std::string(g_pcCode), res, err](Job&) {
                            return pc_verify(l, s, code, res->first, res->second, *err);
                        },
                        [res, err](bool ok) {
                            if (!ok) {
                                g_err = *err;
                                if (err->find("bulunamad") != std::string::npos) g_pcStep = 0;
                                return;
                            }
                            if (res->first) {
                                g_pcStep = 2;
                                g_name[0] = 0;
                                return;
                            }
                            if (res->second >= 3) {
                                g_err = T("3 yanlış deneme: PhotonChat sunucusu bu cihazı engelledi.");
                                g_pcStep = 0;
                            } else {
                                g_err = Ts("Kod yanlış. Deneme: ") + std::to_string(res->second) + " / 3";
                            }
                        });
        }
        ImGui::EndDisabled();
        if (ImGui::Button(T("Vazgeç##pc"), ImVec2(100, 0))) g_pcStep = 0;
        return;
    }
    // Bağlandı: hesap oluştur
    ImGui::TextColored(kOk, "%s %s", T("PhotonChat bağlandı:"), (g_pc.ownerName.empty() ? g_pc.code : g_pc.ownerName).c_str());
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted(T("Hesap oluştur"));
    ImGui::PopFont();
    const bool ok = name_row();
    row("");
    ImGui::BeginDisabled(!ok);
    if (accent_button(T("Hesabı oluştur"), ImVec2(180, 0))) {
        Account x;
        x.type = AccType::PhotonChat;
        x.name = g_name;
        x.pcOwner = g_pc.ownerFip;
        x.pcOwnerName = g_pc.ownerName;
        x.pcServer = g_pc.server;
        x.pcCode = g_pc.code;
        add_account(a, x);
        g_pcStep = 0;
        g_pcAddr[0] = 0;
        reset_form();
    }
    ImGui::EndDisabled();
}

} // namespace

void page_accounts(App& a) {
    page_header(T("Hesaplar"), T("Hesap ekle, seç ve yönet. Hesaplar bu bilgisayarda şifreli accounts.bin dosyasında saklanır."));
    account_list(a);

    card_begin("##ekle", T("Hesap ekle"));
    row(T("Tür"));
    for (int i = 0; i < kAccTypeCount; ++i) {
        if (i) ImGui::SameLine();
        if (ImGui::RadioButton(type_label(static_cast<AccType>(i)), g_type == i) && g_type != i) {
            g_type = i;
            reset_form();
        }
    }
    ImGui::Dummy(ImVec2(0, 2));
    const AccType t = static_cast<AccType>(g_type);
    if (t == AccType::Microsoft) form_microsoft(a);
    else if (t == AccType::PhotonChat) form_photonchat(a);
    else form_local(a, t);
    if (!g_err.empty()) ImGui::TextColored(kWarn, "%s", g_err.c_str());
    card_end();
    muted_wrapped((Ts("Hesap dosyası: ") + U(a.accounts_file())).c_str());
}

void unlock_popup(App& a) {
    const char* title = T("Hesap şifresi##kilit");
    if (a.askUnlock && !ImGui::IsPopupOpen(title)) {
        ImGui::OpenPopup(title);
        g_unlock[0] = 0;
        g_info.clear();
    }
    ImGui::SetNextWindowSize(ImVec2(420, 0));
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize)) return;
    const Account* cur = a.accs.active_account();
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::TextWrapped("%s %s", T("Şifreyi gir:"), cur ? cur->name.c_str() : "");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enter = ImGui::InputText("##kilit", g_unlock, sizeof(g_unlock), ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
    if (!g_info.empty()) ImGui::TextColored(kWarn, "%s", g_info.c_str());
    const bool go = accent_button(T("Aç ve oyna"), ImVec2(180, 0)) || enter;
    ImGui::SameLine();
    const bool cancel = ImGui::Button(T("Vazgeç##kilit"), ImVec2(120, 0));
    if (go && cur) {
        if (check_password(*cur, g_unlock)) {
            a.unlocked.push_back(cur->id);
            a.askUnlock = false;
            clear_secret(g_unlock, sizeof(g_unlock));
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            a.play();
            return;
        }
        g_info = T("Şifre yanlış");
    }
    if (cancel || !cur) {
        a.askUnlock = false;
        clear_secret(g_unlock, sizeof(g_unlock));
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace hl
