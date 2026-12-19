// page_music.cpp — v7.3 Müzik Merkezi: mini oynatıcı barı, Müzik sayfası, oyun köprüsü (music_ui.h).
// Müzik launcher sürecinde çalar; oyuna yalnızca "Şu an çalıyor" satırı ve kısayol komutları gider (music_link.h).
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>

#include "app.h"
#include "imgui_internal.h"
#include "ui_fx.h"
#include "ui_icons.h"
#include "ui_shell.h"

namespace hl {
using namespace hl::ui;


namespace {

using music::NowPlaying;
using music::State;

const char* kVibeKeys[] = {"lofi", "synthwave", "gaming", "focus"};

const char* vibe_name(int i) {
    switch (i) {
    case 0: return T("Lo-Fi");
    case 1: return T("Synthwave");
    case 2: return T("Gaming Beats");
    default: return T("Odak");
    }
}

const char* state_label(State s) {
    switch (s) {
    case State::Idle: return T("Durduruldu");
    case State::Connecting: return T("Bağlanıyor");
    case State::Buffering: return T("Arabelleğe alınıyor");
    case State::Playing: return T("Çalıyor");
    case State::Paused: return T("Duraklatıldı");
    case State::Reconnecting: return T("Yeniden bağlanıyor");
    case State::Ended: return T("Bitti");
    case State::Error: return T("Hata");
    }
    return "";
}

void ensure(App& a) {
    MusicUi& m = a.mus;
    if (!m.loaded) {
        m.loaded = true;
        m.stations = music::builtin_stations();
        std::error_code ec;
        const fs::path extra = data_file("music-stations.json");
        if (fs::is_regular_file(extra, ec)) {
            std::vector<music::Station> ex;
            std::string err, text;
            std::ifstream in(extra, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            text = ss.str();
            if (text.size() < (1u << 20) && music::parse_stations(text, ex, err)) m.stations = music::merge_stations(m.stations, ex);
            else a.add("music-stations.json okunamadı: " + err);
        }
        std::snprintf(m.folder, sizeof(m.folder), "%s", a.cfg.musicFolder.c_str());
        if (const music::Station* st = music::find_station(m.stations, a.cfg.musicStation))
            for (int i = 0; i < 4; ++i)
                if (st->vibe == kVibeKeys[i]) m.vibe = i;
    }
    if (!m.spConfigured) {
        m.spConfigured = true;
        std::snprintf(m.spId, sizeof(m.spId), "%s", a.cfg.spotifyClientId.c_str());
        m.sp.set_opener([](const std::string& u) { return open_url(u); });
        if (spotify::client_id_ok(a.cfg.spotifyClientId)) {
            m.sp.configure(data_file("spotify.bin"), a.cfg.spotifyClientId);
            m.sp.set_mode(m.source == MusicUi::Media ? 1 : 0);
            m.sp.start();
        }
    }
    if (!m.player) {
        music::PlayerOptions o;
        o.nullBackend = std::getenv("PPL_AUDIO_NULL") != nullptr;  // ekran görüntüsü / ses kartsız test makinesi
        m.player = std::make_unique<music::Player>(o);
        m.player->set_volume(a.cfg.musicVolume);
    }
}

void play_station(App& a, const music::Station& st) {
    ensure(a);
    a.mus.source = MusicUi::Radio;
    a.mus.player->play_station(st);
    if (a.cfg.musicStation != st.id) a.cfg.musicStation = st.id, config_save(a.cfg);
}

bool play_file_at(App& a, int idx) {
    MusicUi& m = a.mus;
    ensure(a);
    if (idx < 0 || idx >= static_cast<int>(m.files.size())) return false;
    std::string err;
    m.source = MusicUi::Local;
    m.fileIdx = idx;
    if (!m.player->play_file(m.files[idx], err)) {
        a.add("Çalınamadı: " + U(m.files[idx].filename()) + " (" + err + ")");
        return false;
    }
    return true;
}

// v7.6 Spotify Connect komutları alsın mı (YouTube ve Spotify kaynağında): Spotify çalıyorsa evet; başka bir çalar
// (ör. YouTube sekmesi) çalıyorsa hayır; Spotify'da duraklatılmış oynatma varsa evet; hiçbir şey yoksa evet (Spotify
// komutu etkin cihaz yoksa bilgisayardaki Spotify'a aktarır).
bool sp_drives(App& a, spotify::Status* out = nullptr) {
    MusicUi& m = a.mus;
    if (m.source != MusicUi::Media || !m.sp.running()) return false;
    const spotify::Status s = m.sp.status();
    if (s.state != spotify::Status::Ready) return false;
    if (out) *out = s;
    if (s.p.has && s.p.playing) return true;
    const media::Info i = m.media.info();
    if (i.found && i.playing && i.app != "Spotify") return false;
    if (s.p.has) return true;
    return !i.found;
}

// Oyun kutusundaki ses yüzdesi: Spotify Connect sürüyorsa cihazın sesi, değilse bilinmiyor (-1).
int sp_volume(App& a) {
    spotify::Status s;
    return sp_drives(a, &s) ? s.p.device.volume : -1;
}

// Son yoklamadan bu yana geçen süreyle ilerletilmiş konum (sn).
double sp_pos(const spotify::Status& s) {
    double ms = static_cast<double>(s.p.progressMs);
    if (s.p.playing) {
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        ms += static_cast<double>(now - s.polledAtMs);
    }
    if (s.p.durationMs > 0) ms = std::min(ms, static_cast<double>(s.p.durationMs));
    return ms / 1000.0;
}

// Unified "şu an": radyo/yerel için oynatıcı, medya kaynağı için algılanan çalar.
struct Now {
    bool        active = false, playing = false, live = false, busy = false;
    std::string source, line1, line2, err;
    double      pos = 0, dur = 0;
    unsigned    serial = 0;
    State       state = State::Idle;
};

Now now_playing(App& a) {
    MusicUi& m = a.mus;
    Now n;
    spotify::Status ss;
    if (sp_drives(a, &ss)) {
        n.source = ss.p.device.name.empty() ? std::string("Spotify") : "Spotify  ·  " + ss.p.device.name;
        n.active = ss.p.has, n.playing = ss.p.playing;
        n.line1 = ss.p.has ? (ss.p.title.empty() ? std::string(T("Spotify")) : ss.p.title) : T("Spotify'da çalan bir şey yok");
        n.line2 = ss.p.has ? ss.p.artist : T("Oynat'a bas: bilgisayardaki Spotify'da çalmaya başlar");
        n.serial = spotify::track_serial(ss.p);
        n.state = ss.p.playing ? State::Playing : ss.p.has ? State::Paused : State::Idle;
        n.pos = sp_pos(ss), n.dur = static_cast<double>(ss.p.durationMs) / 1000.0;
        n.err = ss.err;
        return n;
    }
    if (m.source == MusicUi::Media) {
        const media::Info i = m.media.info();
        n.source = i.found ? i.app : T("Medya");
        n.active = i.found, n.playing = i.playing;
        n.line1 = i.hasMeta ? i.title : i.found ? (i.playing ? T("Çalıyor") : T("Duraklatıldı")) : T("Çalan bir uygulama bulunamadı");
        n.line2 = i.hasMeta ? i.artist : i.found ? i.app : T("Spotify ya da YouTube'u aç, buradan yönet");
        n.serial = static_cast<unsigned>(std::hash<std::string>{}(i.artist + "\t" + i.title));
        n.state = i.playing ? State::Playing : i.found ? State::Paused : State::Idle;
        return n;
    }
    if (!m.player) {
        n.source = T("Radyo");
        n.line1 = T("Müzik kapalı");
        n.line2 = T("Bir istasyon seç ya da yerel klasör ekle");
        return n;
    }
    const NowPlaying p = m.player->snapshot();
    n.state = p.state;
    n.active = p.state != State::Idle;
    n.playing = p.state == State::Playing;
    n.busy = p.state == State::Connecting || p.state == State::Buffering || p.state == State::Reconnecting;
    n.live = p.source == music::Source::Radio;
    n.source = p.source == music::Source::File ? T("Yerel") : T("Radyo");
    n.pos = p.position, n.dur = p.duration, n.serial = p.trackSerial;
    if (!n.active) {
        n.line1 = T("Müzik kapalı");
        n.line2 = T("Bir istasyon seç ya da yerel klasör ekle");
        return n;
    }
    n.line1 = !p.title.empty() ? p.title : p.sourceName;
    n.line2 = n.live ? (p.artist.empty() ? p.sourceName : p.artist + "  ·  " + p.sourceName) : p.artist;
    if (p.state == State::Error || p.state == State::Reconnecting) n.err = p.error;
    return n;
}

void cmd_toggle(App& a) {
    MusicUi& m = a.mus;
    if (sp_drives(a)) return m.sp.command({spotify::CmdKind::Toggle});
    if (m.source == MusicUi::Media) return m.media.command(media::Cmd::PlayPause);
    ensure(a);
    const NowPlaying p = m.player->snapshot();
    if (p.state == State::Playing || p.state == State::Buffering || p.state == State::Connecting || p.state == State::Reconnecting)
        return m.player->set_paused(true);
    if (p.state == State::Paused) return m.player->set_paused(false);
    // Durmuş: son istasyonu ya da seçili dosyayı başlat.
    if (m.source == MusicUi::Local && !m.files.empty()) {
        play_file_at(a, m.fileIdx < 0 ? 0 : m.fileIdx);
        return;
    }
    const music::Station* st = music::find_station(m.stations, a.cfg.musicStation);
    if (!st) {
        for (const auto& s : m.stations)
            if (s.vibe == kVibeKeys[m.vibe]) {
                st = &s;
                break;
            }
    }
    if (st) play_station(a, *st);
}

void cmd_step(App& a, int dir) {
    MusicUi& m = a.mus;
    if (sp_drives(a)) return m.sp.command({dir > 0 ? spotify::CmdKind::Next : spotify::CmdKind::Prev});
    if (m.source == MusicUi::Media) return m.media.command(dir > 0 ? media::Cmd::Next : media::Cmd::Prev);
    ensure(a);
    if (m.source == MusicUi::Local) {
        if (m.files.empty()) return;
        int next = m.fileIdx;
        if (m.shuffle && m.files.size() > 1) {
            static std::mt19937 rng{std::random_device{}()};
            while (next == m.fileIdx) next = static_cast<int>(rng() % m.files.size());
        } else {
            next = music::step_index(m.fileIdx, static_cast<int>(m.files.size()), dir);
        }
        play_file_at(a, next);
        return;
    }
    // Radyo: aynı vibe içindeki sonraki istasyon.
    std::vector<const music::Station*> list;
    for (const auto& s : m.stations)
        if (s.vibe == kVibeKeys[m.vibe]) list.push_back(&s);
    if (list.empty()) return;
    int cur = -1;
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (list[i]->id == a.cfg.musicStation) cur = i;
    play_station(a, *list[music::step_index(cur, static_cast<int>(list.size()), dir)]);
}

void cmd_volume(App& a, int delta) {
    MusicUi& m = a.mus;
    if (sp_drives(a)) return m.sp.command({spotify::CmdKind::VolumeStep, delta > 0 ? 10 : -10});
    if (m.source == MusicUi::Media) return m.media.command(delta > 0 ? media::Cmd::VolUp : media::Cmd::VolDown);
    ensure(a);
    a.cfg.musicVolume = std::clamp(a.cfg.musicVolume + delta, 0, 100);
    m.player->set_volume(a.cfg.musicVolume);
    config_save(a.cfg);
}

void set_source(App& a, int src) {
    MusicUi& m = a.mus;
    if (m.source == src) return;
    if (m.source != MusicUi::Media && src == MusicUi::Media && m.player) m.player->stop();  // aynı anda iki müzik çalmasın
    m.source = src;
    if (src == MusicUi::Media) m.media.start();
    m.sp.set_mode(src == MusicUi::Media ? 2 : 0);
}

// Yuvarlak ikon butonu (mini bar ve sayfa kontrolleri).
bool icon_btn(const char* id, Icon icon, float d, bool accent, bool enabled = true) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(d, d));
    ImGui::EndDisabled();
    const bool hov = ImGui::IsItemHovered() && enabled;
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float t = fx::tween(ImGui::GetItemID(), hov ? 1.f : 0.f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p.x + d * 0.5f, p.y + d * 0.5f);
    if (accent) {
        const int v0 = dl->VtxBuffer.Size;
        dl->AddCircleFilled(c, d * 0.5f, IM_COL32_WHITE, 40);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, ImVec2(p.x + d, p.y + d),
                                                      ImGui::GetColorU32(mix(kAccent, kAccentHi, t)), ImGui::GetColorU32(kAccent2));
    } else if (t > 0.01f) {
        dl->AddCircleFilled(c, d * 0.5f, ImGui::GetColorU32(with_alpha(kHover, kHover.w * 2.5f * t)), 32);
    }
    const ImVec4 ic = !enabled ? kMuted : accent ? kOnAccent : mix(kMuted, kText, 0.55f + 0.45f * t);
    draw_icon(dl, icon, c, d * (accent ? 0.42f : 0.5f), ImGui::GetColorU32(ic));
    fx::focus_ring(dl, p, ImVec2(p.x + d, p.y + d), d * 0.5f);
    return pressed && enabled;
}

std::string mmss(double s) {
    const int t = static_cast<int>(s);
    char b[16];
    std::snprintf(b, sizeof(b), "%d:%02d", t / 60, t % 60);
    return b;
}

// Metni genişliğe sığdırır (sonuna "...").
std::string fit(const std::string& s, float w) {
    if (ImGui::CalcTextSize(s.c_str()).x <= w) return s;
    std::string r = s;
    while (!r.empty() && ImGui::CalcTextSize((r + "...").c_str()).x > w) {
        r.pop_back();
        while (!r.empty() && (static_cast<unsigned char>(r.back()) & 0xC0) == 0x80) r.pop_back();
    }
    return r + "...";
}

void open_https(App& a, const std::string& url) {
    std::string err;
    if (!open_in_browser(url, err)) a.add("Tarayıcı açılamadı: " + err);
}

} // namespace

void music_bar(App& a) {
    MusicUi& m = a.mus;
    if (!m.loaded || !m.spConfigured) ensure(a);
    m.drawnAt = std::chrono::steady_clock::now();
    const Now n = now_playing(a);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float W = ImGui::GetContentRegionAvail().x, H = 64.f;
    fx::glass(dl, p0, ImVec2(p0.x + W, p0.y + H), 0.f, n.playing ? 0.25f : 0.f, with_alpha(kSide, 0.96f));
    dl->AddLine(p0, ImVec2(p0.x + W, p0.y), ImGui::GetColorU32(kBorder));

    // Kapak: vurgu degradeli kare + kaynak ikonu (radyo / nota / medya).
    const float cs = 44.f;
    const ImVec2 ca(p0.x + 18, p0.y + (H - cs) * 0.5f), cb(ca.x + cs, ca.y + cs);
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(ca, cb, IM_COL32_WHITE, 10.f);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, ca, cb, ImGui::GetColorU32(with_alpha(kAccent, 0.85f)),
                                                  ImGui::GetColorU32(with_alpha(kAccent2, 0.85f)));
    draw_icon(dl, m.source == MusicUi::Radio ? Icon::Radio : Icon::Music, ImVec2(ca.x + cs * 0.5f, ca.y + cs * 0.5f), 22.f,
              ImGui::GetColorU32(kOnAccent));

    // Başlık bloğu (tıklayınca Müzik sayfası).
    const float textX = cb.x + 14, ctrlW = 3 * 40.f + 16, rightW = 230.f;
    const float textW = std::max(80.f, (W - (textX - p0.x)) - ctrlW - rightW - 40.f);
    ImGui::SetCursorScreenPos(ImVec2(textX, p0.y + 8));
    if (ImGui::InvisibleButton("##muzikbaslik", ImVec2(textW, H - 16))) shell_open_music();
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PushFont(g_font.semi);
    dl->AddText(ImVec2(textX, p0.y + 13), ImGui::GetColorU32(kText), fit(n.line1, textW).c_str());
    ImGui::PopFont();
    std::string sub = n.err.empty() ? n.line2 : n.err;
    if (n.busy) sub = std::string(state_label(n.state)) + (n.err.empty() ? "" : "  ·  " + n.err);
    dl->AddText(ImVec2(textX, p0.y + 35), ImGui::GetColorU32(n.err.empty() ? kMuted : kWarn), fit(sub, textW).c_str());

    // Kontroller: önceki, oynat/duraklat, sonraki (ortada).
    const float cx = p0.x + std::max(textX - p0.x + textW + 20, (W - ctrlW) * 0.5f);
    ImGui::SetCursorScreenPos(ImVec2(cx, p0.y + 14));
    if (icon_btn("##onceki", Icon::Prev, 36, false)) cmd_step(a, -1);
    ImGui::SameLine(0, 4);
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, p0.y + 10));
    if (icon_btn("##oynat", n.playing || n.busy ? Icon::Pause : Icon::Play, 44, true)) cmd_toggle(a);
    ImGui::SameLine(0, 4);
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, p0.y + 14));
    if (icon_btn("##sonraki", Icon::Next, 36, false)) cmd_step(a, +1);

    // Sağ: CANLI / süre, ses.
    const float rx = p0.x + W - rightW;
    if (n.live && n.active) {
        const ImVec2 pa(rx, p0.y + 22), pb(rx + 50, p0.y + 42);
        dl->AddRectFilled(pa, pb, ImGui::GetColorU32(with_alpha(kSecond, 0.22f)), 10.f);
        dl->AddCircleFilled(ImVec2(pa.x + 10, pa.y + 10), 3.f, ImGui::GetColorU32(kSecond));
        dl->AddText(ImVec2(pa.x + 17, pa.y + 2), ImGui::GetColorU32(readable(kSecondInk)), T("CANLI"));
    } else if (n.dur > 0) {
        const std::string t = mmss(n.pos) + " / " + mmss(n.dur);
        dl->AddText(ImVec2(rx + 70 - ImGui::CalcTextSize(t.c_str()).x, p0.y + 24), ImGui::GetColorU32(kMuted), t.c_str());
    }
    if (m.source != MusicUi::Media) {
        ImGui::SetCursorScreenPos(ImVec2(rx + 78, p0.y + 18));
        if (icon_btn("##ses", a.cfg.musicVolume == 0 ? Icon::Mute : Icon::Volume, 28, false)) {
            static int before = 60;
            if (a.cfg.musicVolume > 0) before = a.cfg.musicVolume, cmd_volume(a, -a.cfg.musicVolume);
            else cmd_volume(a, before);
        }
        ImGui::SameLine(0, 6);
        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, p0.y + 22));
        ImGui::SetNextItemWidth(100);
        int v = a.cfg.musicVolume;
        if (ImGui::SliderInt("##muzikses", &v, 0, 100, "%d%%")) {
            a.cfg.musicVolume = v;
            ensure(a);
            m.player->set_volume(v);
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) config_save(a.cfg);
    } else if (spotify::Status ss; sp_drives(a, &ss) && ss.p.device.volume >= 0 && ss.p.device.canVolume) {
        ImGui::SetCursorScreenPos(ImVec2(rx + 78, p0.y + 18));
        draw_icon(dl, Icon::Volume, ImVec2(rx + 92, p0.y + 32), 18.f, ImGui::GetColorU32(kMuted));
        ImGui::SetCursorScreenPos(ImVec2(rx + 112, p0.y + 22));
        ImGui::SetNextItemWidth(100);
        static int spv = -1;
        int v = spv >= 0 ? spv : ss.p.device.volume;
        if (ImGui::SliderInt("##spses", &v, 0, 100, "%d%%")) spv = v;
        if (ImGui::IsItemDeactivatedAfterEdit()) m.sp.command({spotify::CmdKind::Volume, v});
        if (!ImGui::IsItemActive()) spv = -1;
    } else {
        ImGui::SetCursorScreenPos(ImVec2(rx + 78, p0.y + 18));
        if (icon_btn("##sesazalt", Icon::Minus, 28, false)) cmd_volume(a, -1);
        ImGui::SameLine(0, 6);
        if (icon_btn("##sesartir", Icon::Plus, 28, false)) cmd_volume(a, +1);
        ImGui::SameLine(0, 8);
        dl->AddText(ImVec2(ImGui::GetCursorScreenPos().x, p0.y + 24), ImGui::GetColorU32(kMuted), T("sistem sesi"));
    }

    // İnce ilerleme çizgisi (yerel dosya).
    if (n.dur > 0) {
        const float f = static_cast<float>(std::clamp(n.pos / n.dur, 0.0, 1.0));
        dl->AddRectFilled(ImVec2(p0.x, p0.y), ImVec2(p0.x + W * f, p0.y + 2), ImGui::GetColorU32(kAccent));
    }
    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy(ImVec2(W, H));
}

namespace {

void radio_body(App& a) {
    MusicUi& m = a.mus;
    const char* vibes[4] = {vibe_name(0), vibe_name(1), vibe_name(2), vibe_name(3)};
    const Icon vic[4] = {Icon::Music, Icon::Sparkle, Icon::Sword, Icon::Chip};
    fx::segmented("##vibe", vibes, vic, 4, m.vibe);
    ImGui::Dummy(ImVec2(0, 6));
    const NowPlaying np = m.player ? m.player->snapshot() : NowPlaying{};
    const float gap = 14.f, avail = ImGui::GetContentRegionAvail().x;
    const int cols = std::max(1, static_cast<int>((avail + gap) / (260.f + gap)));
    const float cw = (avail - gap * (cols - 1)) / cols, ch = 92.f;
    int i = 0;
    for (const auto& st : m.stations) {
        if (st.vibe != kVibeKeys[m.vibe]) continue;
        if (i % cols) ImGui::SameLine(0, gap);
        ImGui::PushID(st.id.c_str());
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool cur = np.stationId == st.id && np.state != State::Idle && np.state != State::Error;
        const bool pressed = ImGui::InvisibleButton("##ist", ImVec2(cw, ch));
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float t = fx::tween(ImGui::GetItemID(), hov ? 1.f : 0.f);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        fx::glass(dl, p, ImVec2(p.x + cw, p.y + ch), 12.f, cur ? 0.9f : 0.25f * t);
        draw_icon(dl, cur && np.state == State::Playing ? Icon::Volume : Icon::Radio, ImVec2(p.x + 30, p.y + 30), 22.f,
                  ImGui::GetColorU32(cur ? kAccentHi : mix(kMuted, kText, t)));
        ImGui::PushFont(g_font.semi);
        dl->AddText(ImVec2(p.x + 54, p.y + 18), ImGui::GetColorU32(kText), fit(st.name, cw - 66).c_str());
        ImGui::PopFont();
        std::string host = st.homepage;
        if (host.rfind("https://", 0) == 0) host = host.substr(8);
        if (!host.empty() && host.back() == '/') host.pop_back();
        dl->AddText(ImVec2(p.x + 54, p.y + 40), ImGui::GetColorU32(kMuted), fit(host, cw - 66).c_str());
        if (cur) {
            const std::string s = np.title.empty() ? state_label(np.state) : (np.artist.empty() ? np.title : np.artist + " - " + np.title);
            dl->AddText(ImVec2(p.x + 18, p.y + 64), ImGui::GetColorU32(readable(kAccentInk)), fit(s, cw - 30).c_str());
        }
        if (pressed) {
            if (cur) cmd_toggle(a);
            else play_station(a, st);
        }
        ImGui::PopID();
        ++i;
    }
    ImGui::Dummy(ImVec2(0, 4));
    muted_wrapped(T("İstasyonlar reklamsız, dinleyici destekli yayınlardır (SomaFM, Nightride FM, I Love Radio). Dinlemek ücretsizdir ama müzik telifsiz değildir: YouTube'a yüklenecek videoya kaydedilirse telif uyarısı gelebilir."));
    if (fx::button(T("Kaynak sitelerini aç"), ImVec2(0, 0), false, Icon::Link)) open_https(a, "https://somafm.com/");
}

void local_body(App& a) {
    MusicUi& m = a.mus;
    row(T("Müzik klasörü"));
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::InputTextWithHint("##muzikklasor", T("ör. C:\\Users\\Ad\\Music"), m.folder, sizeof(m.folder));
    ImGui::SameLine();
    if (fx::button(T("Tara"), ImVec2(0, 0), true, Icon::Refresh) || (!m.files.size() && m.scanMsg.empty() && m.folder[0])) {
        m.files = music::scan_folder(P(m.folder));
        m.fileIdx = -1;
        m.scanMsg = std::to_string(m.files.size()) + " " + T("dosya bulundu (MP3, FLAC, WAV)");
        if (a.cfg.musicFolder != m.folder) a.cfg.musicFolder = m.folder, config_save(a.cfg);
    }
    ImGui::SameLine();
    if (!m.folder[0] && fx::button(T("Müzik klasörünü kullan"), ImVec2(0, 0), false, Icon::Folder)) {
        const fs::path d = downloads_dir().parent_path() / "Music";
        std::snprintf(m.folder, sizeof(m.folder), "%s", U(d).c_str());
        m.scanMsg.clear();
    }
    if (!m.scanMsg.empty()) {
        ImGui::SameLine(0, 14);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kMuted, "%s", m.scanMsg.c_str());
    }
    row(T("Karışık çal"));
    ImGui::Checkbox("##karisik", &m.shuffle);
    ImGui::Dummy(ImVec2(0, 6));
    const NowPlaying np = m.player ? m.player->snapshot() : NowPlaying{};
    ImGui::BeginChild("##dosyalar", ImVec2(0, std::min(360.f, 30.f * std::max<std::size_t>(1, m.files.size()) + 8)), ImGuiChildFlags_None);
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(m.files.size()), 30.f);
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
            const bool cur = m.source == MusicUi::Local && i == m.fileIdx && np.source == music::Source::File && np.state != State::Idle;
            ImGui::PushID(i);
            if (ImGui::Selectable(U(m.files[i].stem()).c_str(), cur, ImGuiSelectableFlags_None, ImVec2(0, 26))) play_file_at(a, i);
            ImGui::PopID();
        }
    ImGui::EndChild();
}

void media_body(App& a) {
    MusicUi& m = a.mus;
    if (!m.media.running()) m.media.start();
    const media::Info i = m.media.info();
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted(i.found ? (std::string(T("Algılanan: ")) + i.app).c_str() : T("Şu an çalan bir uygulama yok"));
    ImGui::PopFont();
    if (i.hasMeta) ImGui::TextColored(kMuted, "%s", (i.artist.empty() ? i.title : i.artist + " - " + i.title).c_str());
    ImGui::Dummy(ImVec2(0, 4));
    if (icon_btn("##m_onceki", Icon::Prev, 36, false)) m.media.command(media::Cmd::Prev);
    ImGui::SameLine(0, 6);
    if (icon_btn("##m_oynat", i.playing ? Icon::Pause : Icon::Play, 44, true)) m.media.command(media::Cmd::PlayPause);
    ImGui::SameLine(0, 6);
    if (icon_btn("##m_sonraki", Icon::Next, 36, false)) m.media.command(media::Cmd::Next);
    const std::string err = m.media.last_error();
    if (!err.empty()) ImGui::TextColored(kWarn, "%s", err.c_str());
    ImGui::Dummy(ImVec2(0, 8));
    row(T("YouTube bağlantısı"));
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::InputTextWithHint("##yt", "https://www.youtube.com/watch?v=...", m.ytUrl, sizeof(m.ytUrl));
    ImGui::SameLine();
    const bool ok = music::youtube_url_ok(m.ytUrl);
    ImGui::BeginDisabled(!ok);
    if (fx::button(T("Tarayıcıda aç"), ImVec2(0, 0), true, Icon::Globe)) open_https(a, m.ytUrl);
    ImGui::EndDisabled();
    hint(T("Video tarayıcında açılır, sonra buradan ve oyunun içinden yönetilir. Çalma listesi bağlantısı da olur."));
    row(T("Hızlı aç"));
    if (fx::button(T("YouTube Music"), ImVec2(0, 0), false, Icon::Music)) open_https(a, "https://music.youtube.com/");
    ImGui::SameLine();
    if (fx::button(T("Spotify Web"), ImVec2(0, 0), false, Icon::Music)) open_https(a, "https://open.spotify.com/");
    ImGui::Dummy(ImVec2(0, 6));
    muted_wrapped(T("Neden YouTube launcher'ın içinde çalmıyor: YouTube kuralları sesi videodan ayırmayı ve gizli oynatıcıyı yasaklıyor. Spotify'ın oynatıcısı da yalnızca tarayıcıda çalışıyor. Bu yüzden PPL bunları çaldıkları yerde yönetir: ücretsiz hesaplarda da çalışır, ek bellek harcamaz."));
#ifdef _WIN32
    muted_wrapped(T("Windows: komutlar medya tuşlarıyla gider (Spotify, Chrome, Edge, Firefox). Şarkı adı Spotify penceresinden ya da açık YouTube sekmesinin başlığından okunur. Ses düğmeleri sistem sesini değiştirir."));
#elif defined(__APPLE__)
    muted_wrapped(T("macOS: Spotify ve Müzik uygulaması yönetilir. İlk komutta macOS izin isteyebilir."));
#else
    muted_wrapped(T("Linux: MPRIS ile tüm çalarlar yönetilir. Şarkı adı ve ses için playerctl paketini kur."));
#endif
}

// v7.6 Spotify Connect kartı: kurulum adımları -> giriş -> tam kontrol (cihazlar, ses, karıştır, tekrar, konum).
void spotify_card(App& a) {
    MusicUi& m = a.mus;
    card_begin("##spotifyconnect", T("Spotify Connect"),
               T("Spotify'ı launcher'dan ve oyunun içinden tam yönet: cihaz seç, ses, karıştır, tekrar, şarkıda ileri geri. İsteğe bağlı, Spotify Premium ister."));
    const spotify::Status st = m.sp.running() ? m.sp.status() : spotify::Status{};
    const bool idOk = spotify::client_id_ok(m.spId);
    auto save_id = [&] {
        a.cfg.spotifyClientId = idOk ? std::string(m.spId) : std::string();
        config_save(a.cfg);
        m.sp.configure(data_file("spotify.bin"), a.cfg.spotifyClientId);
        m.sp.set_mode(2);
        m.sp.start();
    };
    if (!m.sp.running() || st.state == spotify::Status::NoClient) {
        muted_wrapped(T("Spotify'ın kuralı gereği her kullanıcı kendi ücretsiz Spotify geliştirici uygulamasını açar (1 dakika). Gizli anahtar gerekmez, şifren launcher'a girmez."));
        ImGui::Dummy(ImVec2(0, 4));
        row(T("1. Uygulama aç"));
        if (fx::button(T("Spotify geliştirici panelini aç"), ImVec2(0, 0), false, Icon::Link)) open_https(a, spotify::kDashboard);
        hint(T("Create app: ad ve açıklama serbest, API olarak Web API'yi işaretle."));
        row(T("2. Redirect URI"));
        const std::string ru = spotify::redirect_uri(spotify::kRedirectPort);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(ru.c_str());
        ImGui::SameLine();
        if (fx::button(T("Kopyala"), ImVec2(0, 0), false, Icon::Copy)) ImGui::SetClipboardText(ru.c_str());
        hint(T("Bu adresi uygulamanın Redirect URIs alanına aynen yapıştır (localhost yazma, Spotify kabul etmiyor)."));
        row(T("3. Client ID"));
        ImGui::SetNextItemWidth(kCtrlW);
        ImGui::InputTextWithHint("##spid", T("32 karakter, ör. 1a2b3c..."), m.spId, sizeof(m.spId), ImGuiInputTextFlags_CharsHexadecimal);
        ImGui::SameLine();
        ImGui::BeginDisabled(!idOk);
        if (fx::button(T("Kaydet ve bağlan"), ImVec2(0, 0), true, Icon::Check)) {
            save_id();
            m.sp.login();
        }
        ImGui::EndDisabled();
        if (m.spId[0] && !idOk) hint(T("Client ID 32 karakterlik onaltılık bir kimliktir (uygulamanın Settings sayfasında)."));
        else hint(T("Başka bir Spotify hesabı kullanacaksan uygulamanın User Management bölümüne o hesabın e-postasını ekle (en çok 5 kişi)."));
        card_end();
        return;
    }
    if (st.state == spotify::Status::LoggedOut) {
        ImGui::TextUnformatted(T("Client ID kayıtlı. Spotify hesabınla izin ver:"));
        ImGui::Dummy(ImVec2(0, 4));
        if (fx::button(T("Spotify'a bağlan"), ImVec2(0, 0), true, Icon::Globe)) m.sp.login();
        ImGui::SameLine();
        if (fx::button(T("Client ID'yi değiştir"), ImVec2(0, 0), false, Icon::Settings)) {
            m.spId[0] = 0;
            a.cfg.spotifyClientId.clear();
            config_save(a.cfg);
            m.sp.configure(data_file("spotify.bin"), "");
        }
        if (!st.err.empty()) ImGui::TextColored(kWarn, "%s", Ts(st.err).c_str());
        card_end();
        return;
    }
    if (st.state == spotify::Status::LoggingIn) {
        ImGui::TextUnformatted(T("Tarayıcıda Spotify'a giriş yap ve izin ver. Bu ekran kendiliğinden güncellenir."));
        ImGui::Dummy(ImVec2(0, 4));
        if (fx::button(T("İptal"), ImVec2(0, 0), false, Icon::Close)) m.sp.cancel_login();
        if (!st.authUrl.empty()) {
            ImGui::SameLine();
            if (fx::button(T("Giriş adresini kopyala"), ImVec2(0, 0), false, Icon::Copy)) ImGui::SetClipboardText(st.authUrl.c_str());
            hint(T("Tarayıcı açılmadıysa adresi kopyalayıp tarayıcına yapıştır."));
        }
        card_end();
        return;
    }
    // Bağlı.
    const spotify::Player& p = st.p;
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted(p.has ? (p.title.empty() ? T("Spotify") : p.title.c_str()) : T("Spotify'da çalan bir şey yok"));
    ImGui::PopFont();
    if (p.has) {
        std::string sub = p.artist;
        if (!p.album.empty() && p.album != p.artist) sub += (sub.empty() ? "" : "  ·  ") + p.album;
        if (!p.device.name.empty()) sub += (sub.empty() ? "" : "  ·  ") + p.device.name;
        ImGui::TextColored(kMuted, "%s", sub.c_str());
    } else {
        ImGui::TextColored(kMuted, "%s", T("Oynat'a bas ya da aşağıdan bir cihaz seç."));
    }
    ImGui::Dummy(ImVec2(0, 4));
    // Konum çubuğu (sürükleyip bırakınca atlar).
    if (p.has && p.durationMs > 0) {
        static float drag = -1.f;
        const float durS = static_cast<float>(p.durationMs) / 1000.f;
        float v = drag >= 0 ? drag : static_cast<float>(sp_pos(st));
        ImGui::SetNextItemWidth(kCtrlW + 120);
        const std::string fmt = mmss(v) + " / " + mmss(durS);
        if (ImGui::SliderFloat("##spkonum", &v, 0.f, durS, fmt.c_str(), ImGuiSliderFlags_NoInput)) drag = v;
        if (ImGui::IsItemDeactivatedAfterEdit()) m.sp.command({spotify::CmdKind::Seek, static_cast<int>(v * 1000.f)});
        if (!ImGui::IsItemActive()) drag = -1.f;
    }
    const auto toggle_btn = [&](const char* id, Icon ic, bool on, const char* tip) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        const bool pr = icon_btn(id, ic, 36, false);
        if (on) ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(c.x + 18, c.y + 33), 2.2f, ImGui::GetColorU32(kAccent));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        return pr;
    };
    if (toggle_btn("##spkaristir", Icon::Shuffle, p.shuffle, p.shuffle ? T("Karıştır: açık") : T("Karıştır: kapalı")))
        m.sp.command({spotify::CmdKind::Shuffle});
    ImGui::SameLine(0, 6);
    if (icon_btn("##sponceki", Icon::Prev, 36, false)) m.sp.command({spotify::CmdKind::Prev});
    ImGui::SameLine(0, 6);
    if (icon_btn("##spoynat", p.playing ? Icon::Pause : Icon::Play, 44, true)) m.sp.command({spotify::CmdKind::Toggle});
    ImGui::SameLine(0, 6);
    if (icon_btn("##spsonraki", Icon::Next, 36, false)) m.sp.command({spotify::CmdKind::Next});
    ImGui::SameLine(0, 6);
    const char* rtip = p.repeat == "track" ? T("Tekrar: bu şarkı") : p.repeat == "context" ? T("Tekrar: liste") : T("Tekrar: kapalı");
    if (toggle_btn("##sptekrar", Icon::Repeat, p.repeat != "off", rtip)) m.sp.command({spotify::CmdKind::Repeat});
    if (p.repeat == "track") {
        ImGui::SameLine(0, 2);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kAccent, "1");
    }
    if (p.has && p.device.volume >= 0 && p.device.canVolume) {
        ImGui::SameLine(0, 18);
        static int vdrag = -1;
        int v = vdrag >= 0 ? vdrag : p.device.volume;
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8);
        ImGui::SetNextItemWidth(160);
        if (ImGui::SliderInt("##spses2", &v, 0, 100, T("Ses %d%%"))) vdrag = v;
        if (ImGui::IsItemDeactivatedAfterEdit()) m.sp.command({spotify::CmdKind::Volume, v});
        if (!ImGui::IsItemActive()) vdrag = -1;
    }
    ImGui::Dummy(ImVec2(0, 6));
    row(T("Çalacağı cihaz"));
    ImGui::SetNextItemWidth(kCtrlW);
    std::string cur = p.has && !p.device.name.empty() ? p.device.name : T("Seç");
    if (ImGui::BeginCombo("##spcihaz", cur.c_str())) {
        if (st.devices.empty()) ImGui::TextColored(kMuted, "%s", T("Açık Spotify yok: bilgisayarda ya da telefonda Spotify'ı aç"));
        for (const spotify::Device& d : st.devices) {
            ImGui::BeginDisabled(d.restricted);
            const std::string label = d.name + "  (" + d.type + ")";
            if (ImGui::Selectable(label.c_str(), d.active) && !d.active) m.sp.command({spotify::CmdKind::Transfer, 0, d.id});
            ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (fx::button(T("Yenile"), ImVec2(0, 0), false, Icon::Refresh)) m.sp.command({spotify::CmdKind::Refresh});
    hint(T("Bilgisayardaki, telefondaki ya da hoparlördeki Spotify'a geç. Müzik seçilen cihazda çalar, launcher yalnızca yönetir."));
    if (!st.err.empty()) ImGui::TextColored(kWarn, "%s", Ts(st.err).c_str());
    ImGui::Dummy(ImVec2(0, 4));
    if (fx::button(T("Bağlantıyı kes"), ImVec2(0, 0), false, Icon::Close)) m.sp.logout();
    card_end();
}

void game_card(App& a) {
    card_begin("##muzikoyun", T("Oyunun içinde"),
               T("HybridEngine'li kategorilerde “Şu an çalıyor” kutusu ve kısayollar. Değişiklik bir sonraki OYNA'da geçerli olur."));
    bool dirty = false;
    auto combo = [&](const char* label, const char* id, std::string& val, std::initializer_list<std::pair<const char*, const char*>> opts) {
        row(label);
        ImGui::SetNextItemWidth(kCtrlW);
        const char* cur = "";
        for (const auto& [k, n] : opts)
            if (val == k) cur = n;
        if (ImGui::BeginCombo(id, cur)) {
            for (const auto& [k, n] : opts)
                if (ImGui::Selectable(n, val == k)) val = k, dirty = true;
            ImGui::EndCombo();
        }
    };
    combo(T("Şu an çalıyor kutusu"), "##mhud", a.cfg.musicHud,
          {{"toast", T("Şarkı değişince 4 saniye")}, {"pinned", T("Sabit")}, {"off", T("Kapalı")}});
    combo(T("Köşe"), "##mkose", a.cfg.musicHudCorner,
          {{"tr", T("Sağ üst")}, {"tl", T("Sol üst")}, {"br", T("Sağ alt")}, {"bl", T("Sol alt")}});
    combo(T("Oyunun kendi müziği"), "##mduck", a.cfg.musicGameMusic,
          {{"duck", T("PPL müziği çalarken %25'e kıs")}, {"mute", T("PPL müziği çalarken sustur")}, {"keep", T("Dokunma")}});
    row(T("Kısayollar"));
    dirty |= ImGui::Checkbox(T("Ctrl + Sol/Sağ şarkı, Ctrl + Yukarı/Aşağı ses, Ctrl + Boşluk duraklat"), &a.cfg.musicKeys);
    hint(T("Sohbet ya da bir menü açıkken kısayollar çalışmaz. Müzik launcher'da çaldığı için launcher'ı kapatırsan müzik de durur."));
    if (dirty) config_save(a.cfg);
    card_end();
}

} // namespace

void page_music(App& a) {
    ensure(a);
    MusicUi& m = a.mus;
    page_header(T("Müzik"), T("Oyundan çıkmadan müzik: hazır radyolar, kendi müzik klasörün ya da Spotify ve YouTube."));
    // 7.6 sorumluluk notu: kayıt/yayındaki müziğin telifi kullanıcıya aittir (her kaynakta görünür).
    muted_wrapped(T("Telif sorumluluğu: Çalınan müziklerin hakları sahiplerine aittir. Bu müzikleri video, canlı yayın ya da kayıtlarda kullanmanın tüm sorumluluğu kullanıcıya aittir. Photon Pulse Launcher (PPL) bu kullanımdan sorumlu değildir."));
    ImGui::Dummy(ImVec2(0, 4));
    const char* srcs[3] = {T("Radyo / Vibe"), T("Yerel Müzik"), T("YouTube ve Spotify")};
    const Icon sic[3] = {Icon::Radio, Icon::Folder, Icon::Globe};
    int sel = m.source;
    if (fx::segmented("##kaynak", srcs, sic, 3, sel)) set_source(a, sel);
    ImGui::Dummy(ImVec2(0, 8));
    // Spotify Connect bağlıysa en üstte (asıl kontrol orası); değilse kurulum kartı medya kontrolünün altında.
    const bool spFirst = m.source == MusicUi::Media && m.sp.running() && m.sp.ready();
    if (spFirst) spotify_card(a);
    card_begin("##muzikkaynak", srcs[m.source]);
    if (m.source == MusicUi::Radio) radio_body(a);
    else if (m.source == MusicUi::Local) local_body(a);
    else media_body(a);
    card_end();
    if (m.source == MusicUi::Media && !spFirst) spotify_card(a);
    game_card(a);
}

bool music_active(App& a) {
    const MusicUi& m = a.mus;
    if (m.link.peer_alive()) return true;
    if (m.source == MusicUi::Media) return m.media.running();
    if (!m.player) return false;
    const State s = m.player->snapshot().state;
    return s != State::Idle && s != State::Error && s != State::Ended;
}

std::vector<std::pair<const char*, std::string>> music_props(App& a) {
    MusicUi& m = a.mus;
    if (!m.link.is_open() && !m.link.open()) a.add("Müzik köprüsü açılamadı: oyun içi kutu ve kısayollar bu oturumda kapalı");
    return {{"music.port", std::to_string(m.link.port())},
            {"music.key", m.link.key()},
            {"music.hud", a.cfg.musicHud},
            {"music.corner", a.cfg.musicHudCorner},
            {"music.keys", a.cfg.musicKeys ? "true" : "false"},
            {"music.gameMusic", a.cfg.musicGameMusic}};
}

void music_tick(App& a) {
    MusicUi& m = a.mus;
    if (m.sp.running()) {  // Spotify yoklama hızı: launcher görünür ya da oyun bağlıysa 2 sn, değilse 8 sn
        const bool seen = std::chrono::steady_clock::now() - m.drawnAt < std::chrono::milliseconds(1500);
        m.sp.set_mode(m.source != MusicUi::Media ? 0 : (seen || m.link.peer_alive()) ? 2 : 1);
    }
    // Yerel dosya bitti: sonraki (karışıksa rastgele).
    if (m.player && m.source == MusicUi::Local && m.player->snapshot().state == State::Ended) cmd_step(a, +1);
    if (!m.link.is_open()) return;
    for (const std::string& c : m.link.poll()) {
        if (c == "toggle") cmd_toggle(a);
        else if (c == "next") cmd_step(a, +1);
        else if (c == "prev") cmd_step(a, -1);
        else if (c == "volup") cmd_volume(a, +5);
        else if (c == "voldown") cmd_volume(a, -5);
        else if (c == "hello") m.lastLine.clear();  // yeni bağlanan oyuna hemen gönder
    }
    if (!m.link.peer_alive()) return;
    if (m.source == MusicUi::Media && !m.media.running()) m.media.start();
    const Now n = now_playing(a);
    const char* st = n.playing ? "playing" : n.busy ? "loading" : n.active ? "paused" : "idle";
    const std::string line = music::link_np(n.serial, st, n.source, n.line2 == n.source ? "" : n.line2, n.line1,
                                            m.source == MusicUi::Media ? sp_volume(a) : a.cfg.musicVolume, a.cfg.musicGameMusic);
    const auto now = std::chrono::steady_clock::now();
    if (line != m.lastLine || now - m.lastSend > std::chrono::seconds(2)) {
        m.link.send(line);
        m.lastLine = line, m.lastSend = now;
    }
}

void music_demo(App& a, const fs::path& folder) {
    ensure(a);
    std::snprintf(a.mus.folder, sizeof(a.mus.folder), "%s", U(folder).c_str());
    a.mus.files = music::scan_folder(folder);
    a.mus.scanMsg = std::to_string(a.mus.files.size()) + " " + T("dosya bulundu (MP3, FLAC, WAV)");
    if (play_file_at(a, 0))
        for (int i = 0; i < 100 && a.mus.player->snapshot().position < 1.0; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));  // çubukta ilerleme görünsün
}

void spotify_demo(App& a, const std::string& mode) {
    ensure(a);
    MusicUi& m = a.mus;
    m.source = MusicUi::Media;
    if (mode != "connected") return;  // setup: Client ID girilmemiş kurulum kartı
    std::snprintf(m.spId, sizeof(m.spId), "%s", "0123456789abcdef0123456789abcdef");
    spotify::Status s;
    s.state = spotify::Status::Ready;
    s.p.has = s.p.playing = true;
    s.p.shuffle = true;
    s.p.repeat = "context";
    s.p.itemType = "track";
    s.p.title = "Midnight City";
    s.p.artist = "M83";
    s.p.album = "Hurry Up, We're Dreaming";
    s.p.uri = "spotify:track:demo";
    s.p.progressMs = 83000, s.p.durationMs = 243000;
    s.p.device = {"pc", "OYUN-PC", "Computer", true, false, true, 64};
    s.devices = {s.p.device, {"tel", "Telefon", "Smartphone", false, false, false, -1}, {"hop", "Salon Hoparlörü", "Speaker", false, false, true, 30}};
    m.sp.demo(s);
}

void music_stop(App& a) {
    a.mus.sp.stop();
    a.mus.media.stop();
    a.mus.player.reset();
    a.mus.link.close();
}

} // namespace hl
