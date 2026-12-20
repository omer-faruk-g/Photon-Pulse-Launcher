// page_handoff.cpp — v7.7 Dünya Devri arayüzü (mantık handoff.cpp'de): Galeri ve Dünyalar sayfasında "Telefona gönder"
// (her dünyada) ve "Telefondan al" düğmeleri, QR kodu ve aktarım durumu penceresi.
#include <cmath>
#include <memory>

#include "app.h"
#include "handoff.h"
#include "qrcodegen.hpp"
#include "sockutil.h"
#include "worlds.h"

namespace hl {
using namespace hl::ui;

namespace {

struct HandoffUi {
    bool open = false;
    bool preparing = false;          // dünya zip'leniyor
    HandoffOffer offer;
    std::string url, error;
    fs::path zip;                    // gönderilen geçici zip (kapanınca silinir)
    std::unique_ptr<HandoffServer> server;
    std::vector<bool> qr;            // modüller
    int qrSize = 0;
};
HandoffUi g_ho;

fs::path temp_dir() { return data_file("devir"); }

// PC'nin yerel ağ adresi: varsayılan ağ geçidine giden arabirim; olmazsa herhangi bir dış adrese giden arabirim
// (UDP connect, paket gitmez).
std::string lan_ip() {
    std::string gw, ip;
    if (default_gateway(gw) && local_ip_toward(gw, ip)) return ip;
    if (local_ip_toward("192.168.1.1", ip)) return ip;
    return "";
}

void make_qr() {
    g_ho.qr.clear();
    g_ho.qrSize = 0;
    try {
        const qrcodegen::QrCode q = qrcodegen::QrCode::encodeText(g_ho.url.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
        g_ho.qrSize = q.getSize();
        g_ho.qr.resize(static_cast<std::size_t>(g_ho.qrSize * g_ho.qrSize));
        for (int y = 0; y < g_ho.qrSize; ++y)
            for (int x = 0; x < g_ho.qrSize; ++x) g_ho.qr[static_cast<std::size_t>(y * g_ho.qrSize + x)] = q.getModule(x, y);
    } catch (...) {
        g_ho.qrSize = 0;
    }
}

void close_session() {
    if (g_ho.server) g_ho.server->stop();
    g_ho.server.reset();
    std::error_code ec;
    if (!g_ho.zip.empty()) fs::remove(g_ho.zip, ec);
    g_ho = HandoffUi{};
}

bool start_server(App& a, HandoffOffer o, const fs::path& zip) {
    o.host = lan_ip();
    if (o.host.empty()) {
        g_ho.error = T("Bu bilgisayarın yerel ağ adresi bulunamadı. Wi-Fi ya da kabloyla bir ağa bağlı olmalısın.");
        return false;
    }
    const fs::path gd = P(active_target(a.cfg).gameDir);
    const fs::path backups = P(a.cfg.mcDir) / "photonpulse" / "backups";
    g_ho.server = std::make_unique<HandoffServer>();
    std::string err;
    if (!g_ho.server->start(o, zip, gd / "saves", backups, temp_dir(), err)) {
        g_ho.error = err;
        g_ho.server.reset();
        return false;
    }
    g_ho.offer = o;
    g_ho.url = handoff_url(o);
    make_qr();
    return true;
}

void draw_qr(float side) {
    if (g_ho.qrSize <= 0) return;
    const int quiet = 3, n = g_ho.qrSize + quiet * 2;
    const float cell = std::floor(side / static_cast<float>(n));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float total = cell * static_cast<float>(n);
    dl->AddRectFilled(p, ImVec2(p.x + total, p.y + total), IM_COL32(255, 255, 255, 255), 8.f);
    for (int y = 0; y < g_ho.qrSize; ++y)
        for (int x = 0; x < g_ho.qrSize; ++x)
            if (g_ho.qr[static_cast<std::size_t>(y * g_ho.qrSize + x)]) {
                const ImVec2 a(p.x + (x + quiet) * cell, p.y + (y + quiet) * cell);
                dl->AddRectFilled(a, ImVec2(a.x + cell, a.y + cell), IM_COL32(10, 12, 16, 255));
            }
    ImGui::Dummy(ImVec2(total, total));
}

std::string human_mb(long long b) {
    char s[32];
    std::snprintf(s, sizeof(s), "%.1f MB", static_cast<double>(b) / (1024.0 * 1024.0));
    return s;
}

} // namespace

bool handoff_active(App&) { return g_ho.open && (g_ho.preparing || (g_ho.server && g_ho.server->running())); }

void handoff_send_world(App& a, const WorldInfo& w) {
    if (g_ho.open) return;
    if (a.watch.running() > 0) return a.add("Dünya Devri: önce oyunu kapat (dünya açıkken kopyalanamaz).");
    close_session();
    g_ho.open = true;
    g_ho.preparing = true;
    auto out = std::make_shared<fs::path>();
    auto err = std::make_shared<std::string>();
    HandoffOffer o;
    o.mode = "send";
    o.name = w.folder;
    o.version = w.version.empty() ? (a.cfg.selMc.empty() ? std::string(kHomeMc) : a.cfg.selMc) : w.version;
    g_ho.offer = o;
    a.job.start(T("Dünya telefona hazırlanıyor"),
                [w, out, err](Job&) { return world_backup(w, temp_dir(), "devir", *out, *err); },
                [&a, out, err, o](bool ok) {
                    g_ho.preparing = false;
                    if (!ok) {
                        g_ho.error = *err;
                        return;
                    }
                    g_ho.zip = *out;
                    if (start_server(a, o, *out)) a.add("Dünya Devri: telefondaki PPL ile QR kodunu okut (" + o.name + ").");
                });
}

void handoff_receive(App& a) {
    if (g_ho.open) return;
    if (a.watch.running() > 0) return a.add("Dünya Devri: önce oyunu kapat.");
    close_session();
    g_ho.open = true;
    HandoffOffer o;
    o.mode = "receive";
    o.version = a.cfg.selMc.empty() ? std::string(kHomeMc) : a.cfg.selMc;
    if (start_server(a, o, {})) a.add("Dünya Devri: telefondaki PPL'de dünyayı seçip QR kodunu okut.");
}

void handoff_popup(App& a) {
    const char* title = T("Dünya Devri##handoff");
    if (g_ho.open && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    ImGui::SetNextWindowSize(ImVec2(680, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22, 18));
    const bool open = ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar();
    if (!open) return;
    const bool send = g_ho.offer.mode == "send" || (g_ho.preparing && g_ho.offer.mode.empty());
    ImGui::PushFont(g_font.semi);
    ImGui::TextWrapped("%s", send ? T("Kaldığın yerden telefonda devam et") : T("Telefondaki dünyayı bu bilgisayara al"));
    ImGui::PopFont();
    if (g_ho.preparing) {
        muted_wrapped(T("Dünya hazırlanıyor..."));
    } else if (!g_ho.error.empty()) {
        ImGui::TextColored(kWarn, "%s", g_ho.error.c_str());
    } else if (g_ho.server) {
        const HandoffServer::Status s = g_ho.server->status();
        using S = HandoffServer::State;
        if (s.state == S::Waiting || s.state == S::Transferring) {
            muted_wrapped(send ? T("Telefonda PPL'i aç, ana ekranda Dünya Devri > Bilgisayardan al'a dokun ve bu kodu okut. Telefon ve bilgisayar aynı Wi-Fi'da olmalı.")
                               : T("Telefonda PPL'i aç, ana ekranda Dünya Devri'ne gir, dünyanın yanındaki PC'ye gönder'e dokun ve bu kodu okut. Telefon ve bilgisayar aynı Wi-Fi'da olmalı."));
            ImGui::Dummy(ImVec2(0, 6));
            draw_qr(260.f);
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextDisabled("%s", T("QR okunmazsa telefonda elle yaz:"));
            ImGui::Text("%s  %s:%d", T("Adres:"), g_ho.offer.host.c_str(), g_ho.offer.port);
            ImGui::PushFont(g_font.semi);
            ImGui::TextUnformatted(handoff_pretty_token(g_ho.offer.token).c_str());
            ImGui::PopFont();
            if (send) ImGui::Text("%s  %s  (%s)", T("Dünya:"), g_ho.offer.name.c_str(), human_mb(g_ho.offer.bytes).c_str());
            ImGui::Text("%s  %s", T("Sürüm:"), g_ho.offer.version.c_str());
            ImGui::Dummy(ImVec2(0, 6));
            if (s.state == S::Transferring && s.total > 0) {
                ImGui::ProgressBar(static_cast<float>(s.done) / static_cast<float>(s.total), ImVec2(300, 0),
                                   (human_mb(s.done) + " / " + human_mb(s.total)).c_str());
            }
            if (!s.message.empty()) ImGui::TextColored(kWarn, "%s", s.message.c_str());
            muted_wrapped(T("Windows güvenlik duvarı sorarsa Özel ağlarda izin ver. Kod 15 dakika ve tek aktarım için geçerli."));
            ImGui::EndGroup();
        } else if (s.state == S::Done) {
            ImGui::TextColored(kOk, "%s", send ? T("Dünya telefona gönderildi. Telefonda kaldığın yerden devam edebilirsin.")
                                               : T("Dünya bu bilgisayara geldi. Kaldığın yerden devam edebilirsin."));
            if (!send) {
                const std::string folder = s.message.substr(0, s.message.find('\n'));
                ImGui::TextDisabled("%s %s", T("Klasör:"), folder.c_str());
                if (s.message.find('\n') != std::string::npos)
                    muted_wrapped(T("Bu dünyanın bilgisayardaki eski hâli yedeklendi (photonpulse/backups) ve .ppl_trash klasörüne taşındı."));
            }
        } else {
            ImGui::TextColored(kWarn, "%s", s.state == S::Expired ? T("Süre doldu. Yeniden başlat.") : s.message.c_str());
        }
    }
    ImGui::Dummy(ImVec2(0, 8));
    if (ImGui::Button(T("Kapat##handoff"), ImVec2(140, 0)) || (!g_ho.preparing && ImGui::IsKeyPressed(ImGuiKey_Escape))) {
        const bool done = g_ho.server && g_ho.server->status().state == HandoffServer::State::Done;
        close_session();
        if (done) media_reload(a);  // gelen dünya listede görünsün
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace hl
