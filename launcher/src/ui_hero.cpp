// ui_hero.cpp — v6.3 Pro Client vitrini (Oyna sayfasının merkezi): etkin kategorinin büyük kartı (ad, Minecraft sürümü,
// Vulkan/OpenGL rozeti, mod sayısı), geniş degrade OYNA butonu ve yanında Hızlı Sunucu Girişi kutusu.
#include <chrono>
#include <set>

#include "app.h"
#include "quickplay.h"
#include "imgui_internal.h"
#include "ui_fx.h"

namespace hl {
using namespace hl::ui;
namespace {

// Mod klasörlerindeki farklı .jar sayısı (aynı ad bir kez): en çok 3 sn'de bir sayılır (yalnızca sayfa çizilirken).
int mod_count(App& a) {
    static std::string dir;
    static int n = 0;
    static auto at = std::chrono::steady_clock::time_point{};
    const fs::path d = a.user_dir();
    const auto now = std::chrono::steady_clock::now();
    if (U(d) != dir || now - at > std::chrono::seconds(3)) {
        dir = U(d), at = now, n = 0;
        std::set<std::string> names;
        for (const fs::path& m : a.mod_dirs()) {
            std::error_code ec;
            for (fs::directory_iterator it(m, ec), end; !ec && it != end; it.increment(ec))
                if (it->path().extension() == ".jar") names.insert(U(it->path().filename()));
        }
        n = static_cast<int>(names.size());
    }
    return n;
}

// Küçük yuvarlak etiket (rozet). accent: degrade dolgu.
void chip(ImDrawList* dl, const char* text, bool accent) {
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const ImVec2 p = ImGui::GetCursorScreenPos(), b(p.x + ts.x + 22, p.y + ts.y + 10);
    if (accent) {
        const int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(p, b, IM_COL32_WHITE, 8.f);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, b, ImGui::GetColorU32(with_alpha(kAccent, 0.22f)),
                                                      ImGui::GetColorU32(with_alpha(kAccent2, 0.22f)));
        dl->AddRect(p, b, ImGui::GetColorU32(with_alpha(kAccent2, 0.55f)), 8.f);
    } else {
        dl->AddRectFilled(p, b, ImGui::GetColorU32(with_alpha(kFrame, 0.9f)), 8.f);
        dl->AddRect(p, b, ImGui::GetColorU32(kBorder), 8.f);
    }
    dl->AddText(ImVec2(p.x + 11, p.y + 5), ImGui::GetColorU32(accent ? kText : kMuted), text);
    ImGui::Dummy(ImVec2(b.x - p.x, b.y - p.y));
    ImGui::SameLine(0, 8);
}

void quick_join(App& a, float w) {
    static char addr[128] = {0};
    ImGui::BeginGroup();
    ImGui::TextDisabled("%s", T("Hızlı Sunucu Girişi"));
    ImGui::SetNextItemWidth(w - 96);
    const bool enter = ImGui::InputTextWithHint("##hizligiris", T("sunucu.adresi:25565"), addr, sizeof(addr),
                                                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsNoBlank);
    ImGui::SameLine(0, 8);
    const std::string n = normalize_server_addr(addr);
    std::string relayCode;
    const bool isCode = relay_code_parse(addr, relayCode);  // v7.8: PPL Röle davet kodu da yapıştırılabilir
    const bool ok = isCode || (!n.empty() && valid_server_addr(n));
    ImGui::BeginDisabled(!ok);
    const bool go = fx::button(T("Bağlan"), ImVec2(88, 0), false, Icon::Link) || (enter && ok);
    ImGui::EndDisabled();
    if (go && isCode) {
        relay_join(a, relayCode);
    } else if (go) {
        a.joinAddr = n;  // başlatınca --quickPlayMultiplayer ile doğrudan bağlanır
        a.play();
    }
    ImGui::EndGroup();
}

} // namespace

void hero_card(App& a) {
    const Category* c = category_active(a.cfg);
    const std::string mc = a.cfg.selMc.empty() ? std::string(kHomeMc) : a.cfg.selMc;
    const bool engine = active_target(a.cfg).home || (engine_supports(mc) && a.cfg.selLoader != "vanilla");
    const float h = 262.f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28, 24));
    ImGui::BeginChild("##vitrin", ImVec2(0, h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::TextDisabled("%s", T("AKTİF KATEGORİ"));
    ImGui::PushFont(g_font.title);
    ImGui::TextUnformatted(c ? c->name.c_str() : "PPL");
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 2));
    chip(dl, ("Minecraft " + mc).c_str(), false);
    chip(dl, gfx_route_label(a), true);
    const std::string mods = std::to_string(mod_count(a)) + " " + T("mod");
    chip(dl, mods.c_str(), false);
    chip(dl, engine ? "HybridEngine" : T("HybridEngine'siz"), engine);
    ImGui::NewLine();
    ImGui::Dummy(ImVec2(0, 10));

    const float avail = ImGui::GetContentRegionAvail().x;
    const float joinW = avail > 640 ? std::min(340.f, avail * 0.42f) : 0.f;
    ImGui::PushFont(g_font.large);
    ImGui::BeginDisabled(a.job.busy() || a.watch.running() > 0);
    const bool play = fx::play_button(T("OYNA"), ImVec2(avail - joinW - (joinW > 0 ? 20 : 0), 64));
    ImGui::EndDisabled();
    ImGui::PopFont();
    if (play) a.play();
    if (joinW > 0) {
        ImGui::SameLine(0, 20);
        ImGui::BeginDisabled(a.job.busy() || a.watch.running() > 0);
        quick_join(a, joinW);
        ImGui::EndDisabled();
    }
    if (a.watch.running() > 0) ImGui::TextColored(kAccentHi, "%s  |  PID %ld", T("Oyun açık: launcher duraklatıldı"), a.lastPid);
    else if (a.job.busy()) ImGui::TextDisabled("%s", a.job.title().c_str());
    else ImGui::TextDisabled("%s", T("Modpack başlatmadan önce doğrulanır."));
    ImGui::EndChild();

    // Kartın camı + sol üstte vurgu degradesinden hafif bir ışık lekesi (içerikten önce çizilmiş gibi arkada kalır).
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    ImDrawList* pd = ImGui::GetWindowDrawList();
    fx::shadow(pd, mn, mx, 10.f, 0.3f);
    fx::glass(pd, mn, mx, 10.f, 0.2f);
    const int v0 = pd->VtxBuffer.Size;
    pd->AddRectFilled(ImVec2(mn.x + 1, mn.y + 1), ImVec2(mx.x - 1, mn.y + 4), IM_COL32_WHITE, 10.f, ImDrawFlags_RoundCornersTop);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(pd, v0, pd->VtxBuffer.Size, mn, ImVec2(mx.x, mn.y), ImGui::GetColorU32(kAccent),
                                                  ImGui::GetColorU32(kAccent2));
    if (joinW <= 0) quick_join(a, ImGui::GetContentRegionAvail().x);  // dar pencere: kutu vitrinin altında
    ImGui::Dummy(ImVec2(0, 8));
}

} // namespace hl
