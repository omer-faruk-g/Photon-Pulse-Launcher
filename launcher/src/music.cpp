// music.cpp — bkz. music.h
#include "music.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "miniaudio.h"
#include "net.h"

namespace hl::music {
namespace {

constexpr ma_uint32 kRate = 48000, kCh = 2;
constexpr ma_uint32 kRingFrames = kRate * 2;             // ~2 sn PCM
constexpr ma_uint32 kPrebufFrames = kRate * 3 / 2;       // akışta 1,5 sn dolmadan çalma başlamaz
constexpr ma_uint32 kFilePrebufFrames = kRate / 4;       // dosyada 0,25 sn yeterli
constexpr std::size_t kFifoBytes = 256u << 10;           // ağ -> çözücü (128 kbps'de ~16 sn)

// Bir çalma oturumu. Ağ thread'i bunu paylaşımlı tutar: durdurulunca kendi başına biter, Player'ı beklemez.
struct Session {
    std::atomic<bool> stop{false};
    std::atomic<bool> paused{false};
    std::shared_ptr<std::atomic<float>> gain;
    ByteFifo fifo{kFifoBytes};
    ma_pcm_rb rb{};
    bool rbOk = false;
    std::atomic<unsigned long long> played{0};  // ses kartına verilen kare
    std::atomic<bool> devStarted{false};

    mutable std::mutex mu;
    NowPlaying np;

    void set(State s, const std::string& err = {}) {
        std::lock_guard<std::mutex> lk(mu);
        if (stop.load() && s != State::Idle) return;
        np.state = s;
        np.error = err;
    }
    State state() const {
        std::lock_guard<std::mutex> lk(mu);
        return np.state;
    }
    ~Session() {
        if (rbOk) ma_pcm_rb_uninit(&rb);
    }
};

// Çözücü bayt kuyruğundan tam istenen kadar okur (kısa okuma, MP3 çözücüsünde dosya sonu sanılmasın).
ma_result on_read(ma_decoder* d, void* out, size_t n, size_t* got) {
    auto* s = static_cast<Session*>(d->pUserData);
    std::size_t k = 0;
    while (k < n) {
        const std::size_t r = s->fifo.read(static_cast<std::uint8_t*>(out) + k, n - k);
        if (r == 0) break;
        k += r;
    }
    *got = k;
    return k == 0 ? MA_AT_END : MA_SUCCESS;
}

// Akış geri sarılamaz: yalnızca ileri atlama (ID3 etiketi vb.) okuyup atarak yapılır.
ma_result on_seek(ma_decoder* d, ma_int64 off, ma_seek_origin origin) {
    // Canlı akışta "başa dön" = şu anki nokta (çözücü yeniden kurulurken ister); geri sarma yoktur.
    if (origin == ma_seek_origin_start && off == 0) return MA_SUCCESS;
    if (origin != ma_seek_origin_current || off < 0) return MA_NOT_IMPLEMENTED;
    auto* s = static_cast<Session*>(d->pUserData);
    std::uint8_t tmp[4096];
    while (off > 0) {
        const std::size_t want = static_cast<std::size_t>(std::min<ma_int64>(off, sizeof(tmp)));
        const std::size_t r = s->fifo.read(tmp, want);
        if (r == 0) return MA_AT_END;
        off -= static_cast<ma_int64>(r);
    }
    return MA_SUCCESS;
}

void on_audio(ma_device* dev, void* out, const void*, ma_uint32 frames) {
    auto* s = static_cast<Session*>(dev->pUserData);
    float* o = static_cast<float*>(out);
    ma_uint32 done = 0;
    if (!s->paused.load(std::memory_order_relaxed) && !s->stop.load(std::memory_order_relaxed)) {
        const float g = s->gain->load(std::memory_order_relaxed);
        while (done < frames) {
            ma_uint32 n = frames - done;
            void* src = nullptr;
            if (ma_pcm_rb_acquire_read(&s->rb, &n, &src) != MA_SUCCESS || n == 0) break;
            const float* f = static_cast<const float*>(src);
            for (ma_uint32 i = 0; i < n * kCh; ++i) o[done * kCh + i] = f[i] * g;
            ma_pcm_rb_commit_read(&s->rb, n);
            done += n;
        }
        s->played.fetch_add(done, std::memory_order_relaxed);
    }
    if (done < frames) std::memset(o + done * kCh, 0, (frames - done) * kCh * sizeof(float));
}

} // namespace

struct Player::Impl {
    PlayerOptions opt;
    ma_context ctx{};
    bool ctxOk = false;
    std::shared_ptr<std::atomic<float>> gain = std::make_shared<std::atomic<float>>(volume_gain(60));
    std::atomic<int> vol{60};
    std::shared_ptr<Session> cur;
    std::thread decodeThread;
    std::mutex mu;  // cur + decodeThread (UI thread'inden çağrılır)
    unsigned serial = 0;
    NowPlaying idle;  // durdurulduktan sonra gösterilen (ör. duraklatılmış radyo)
    Station pausedStation;
    bool pausedRadio = false;

    bool ensure_ctx(std::string& err) {
        if (ctxOk) return true;
        ma_result r;
        if (opt.nullBackend) {
            ma_backend b[] = {ma_backend_null};
            r = ma_context_init(b, 1, nullptr, &ctx);
        } else {
            r = ma_context_init(nullptr, 0, nullptr, &ctx);
        }
        if (r != MA_SUCCESS) {
            err = std::string("ses aygiti acilamadi: ") + ma_result_description(r);
            return false;
        }
        return ctxOk = true;
    }

    void stop_locked() {
        if (cur) {
            cur->stop = true;
            cur->fifo.close();
        }
        if (decodeThread.joinable()) decodeThread.join();
        cur.reset();
    }

    // Çözücü thread'i: ses aygıtını da o açar ve kapatır (UI thread'i ses aygıtına hiç dokunmaz).
    void decode_loop(std::shared_ptr<Session> s, bool isFile, fs::path file) {
        ma_decoder dec;
        ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, kCh, kRate);
        ma_result r;
        if (isFile) {
#ifdef _WIN32
            r = ma_decoder_init_file_w(file.wstring().c_str(), &cfg, &dec);
#else
            r = ma_decoder_init_file(file.string().c_str(), &cfg, &dec);
#endif
        } else {
            cfg.encodingFormat = ma_encoding_format_mp3;
            r = ma_decoder_init(on_read, on_seek, s.get(), &cfg, &dec);
        }
        if (r != MA_SUCCESS) {
            if (!s->stop && s->state() != State::Error) s->set(State::Error, isFile ? "dosya cozulemedi (MP3/FLAC/WAV olmali)" : "akis cozulemedi (MP3 olmali)");
            s->fifo.close();
            return;
        }
        if (isFile) {
            ma_uint64 len = 0;
            if (ma_decoder_get_length_in_pcm_frames(&dec, &len) == MA_SUCCESS && len > 0) {
                std::lock_guard<std::mutex> lk(s->mu);
                s->np.duration = static_cast<double>(len) / kRate;
            }
        }
        ma_device dev;
        bool devOk = false;
        const ma_uint32 prebuf = isFile ? kFilePrebufFrames : kPrebufFrames;
        bool eof = false;
        while (!s->stop) {
            ma_uint32 n = 4096;
            void* dst = nullptr;
            if (!eof && ma_pcm_rb_available_write(&s->rb) >= n && ma_pcm_rb_acquire_write(&s->rb, &n, &dst) == MA_SUCCESS) {
                ma_uint64 got = 0;
                const ma_result rr = ma_decoder_read_pcm_frames(&dec, dst, n, &got);
                ma_pcm_rb_commit_write(&s->rb, static_cast<ma_uint32>(got));
                if (got == 0 && rr != MA_SUCCESS) {
                    // Akışta çözücünün "bitti" demesi (ör. ortada bir Xing/Info çerçevesi, bozuk çerçeve) akışın bittiği
                    // anlamına gelmez: kuyruk açıksa çözücü yeniden kurulur ve kaldığı yerden eşlenir.
                    if (!isFile && !s->fifo.closed() && !s->stop) {
                        ma_decoder_uninit(&dec);
                        if (ma_decoder_init(on_read, on_seek, s.get(), &cfg, &dec) == MA_SUCCESS) continue;
                        if (!s->stop && s->state() != State::Error) s->set(State::Error, "akis cozulemedi (MP3 olmali)");
                        s->fifo.close();
                        if (devOk) ma_device_uninit(&dev);
                        return;
                    }
                    eof = true;
                }
            } else if (eof && ma_pcm_rb_available_read(&s->rb) == 0) {
                if (!s->stop && s->state() != State::Error) s->set(isFile ? State::Ended : State::Error, isFile ? "" : "akis bitti");
                break;
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));  // halka dolu: uyur, CPU harcamaz
            }
            if (!devOk && (ma_pcm_rb_available_read(&s->rb) >= prebuf || eof)) {
                ma_device_config dc = ma_device_config_init(ma_device_type_playback);
                dc.playback.format = ma_format_f32;
                dc.playback.channels = kCh;
                dc.sampleRate = kRate;
                dc.dataCallback = on_audio;
                dc.pUserData = s.get();
                dc.performanceProfile = ma_performance_profile_conservative;  // büyük periyot: daha az uyanma
                if (ma_device_init(&ctx, &dc, &dev) != MA_SUCCESS || ma_device_start(&dev) != MA_SUCCESS) {
                    s->set(State::Error, "ses cikisi bulunamadi (hoparlor ya da kulaklik bagli mi?)");
                    break;
                }
                devOk = true;
                s->devStarted = true;
                const State st = s->state();
                if (st == State::Connecting || st == State::Buffering) s->set(State::Playing);
            }
        }
        s->fifo.close();
        if (devOk) ma_device_uninit(&dev);
        ma_decoder_uninit(&dec);
    }

    static void net_loop(std::shared_ptr<Session> s, std::string url) {
        int attempt = 0;
        {
            std::string err;
            if (!net_url_ok("", url, NetPolicy{}, err)) {  // ağ politikası: yalnızca https (yerel ağda http)
                s->set(State::Error, err);
                s->fifo.close();
                return;
            }
        }
        while (!s->stop) {
            IcyDemux demux;
            std::vector<std::uint8_t> audio;
            bool gotData = false;
            std::string ctype, err;
            StreamHandler h;
            h.on_header = [&](const std::string& k, const std::string& v) {
                if (k == "icy-metaint") {
                    const long m = std::strtol(v.c_str(), nullptr, 10);
                    if (m > 0 && m <= (1 << 20)) demux = IcyDemux(static_cast<std::size_t>(m));
                } else if (k == "content-type") {
                    ctype = v;
                }
            };
            h.on_data = [&](const char* p, std::size_t n) {
                if (!gotData) {
                    gotData = true;
                    if (!ctype.empty() && ctype.find("mpeg") == std::string::npos && ctype.find("mp3") == std::string::npos &&
                        ctype.find("octet-stream") == std::string::npos) {
                        err = "desteklenmeyen akis bicimi (" + ctype + "), MP3 gerekli";
                        return false;
                    }
                    attempt = 0;
                    const State st = s->state();
                    if (st == State::Connecting || st == State::Reconnecting)
                        s->set(s->devStarted ? State::Playing : State::Buffering);
                }
                audio.clear();
                if (demux.feed(reinterpret_cast<const std::uint8_t*>(p), n, audio)) {
                    std::lock_guard<std::mutex> lk(s->mu);
                    split_artist_title(demux.title(), s->np.artist, s->np.title);
                    ++s->np.trackSerial;
                }
                return audio.empty() || s->fifo.write(audio.data(), audio.size());
            };
            const int st = http_stream(url, {"Icy-MetaData: 1", "Accept: audio/mpeg, */*"}, h, err, &s->stop);
            if (s->stop) break;
            if (err.rfind("desteklenmeyen", 0) == 0) {
                s->set(State::Error, err);
                s->fifo.close();
                break;
            }
            if (st >= 400 && st < 500) {  // istasyon kaldırılmış: yeniden denemek boşuna
                s->set(State::Error, "istasyon yanit vermiyor (HTTP " + std::to_string(st) + ")");
                s->fifo.close();
                break;
            }
            s->set(State::Reconnecting, err.empty() ? "baglanti koptu" : err);
            const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(reconnect_delay_ms(attempt++));
            while (!s->stop && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    std::shared_ptr<Session> new_session(Source src, const std::string& name, const std::string& stationId) {
        auto s = std::make_shared<Session>();
        s->gain = gain;
        s->rbOk = ma_pcm_rb_init(ma_format_f32, kCh, kRingFrames, nullptr, nullptr, &s->rb) == MA_SUCCESS;
        s->np.state = State::Connecting;
        s->np.source = src;
        s->np.sourceName = name;
        s->np.stationId = stationId;
        s->np.trackSerial = ++serial;
        return s;
    }

    void start_stream(const std::string& url, const std::string& name, const std::string& id) {
        std::lock_guard<std::mutex> lk(mu);
        stop_locked();
        pausedRadio = false;
        std::string err;
        auto s = new_session(Source::Radio, name, id);
        if (!s->rbOk || !ensure_ctx(err)) {
            idle = s->np;
            idle.state = State::Error;
            idle.error = err.empty() ? "bellek ayrilamadi" : err;
            return;
        }
        cur = s;
        std::thread(net_loop, s, url).detach();  // durunca kendisi biter (Session paylaşımlı)
        decodeThread = std::thread([this, s] { decode_loop(s, false, {}); });
    }
};

Player::Player(PlayerOptions opt) : d_(std::make_unique<Impl>()) { d_->opt = opt; }

Player::~Player() {
    {
        std::lock_guard<std::mutex> lk(d_->mu);
        d_->stop_locked();
    }
    if (d_->ctxOk) ma_context_uninit(&d_->ctx);
}

void Player::play_station(const Station& st) {
    d_->start_stream(st.url, st.name, st.id);
    std::lock_guard<std::mutex> lk(d_->mu);
    d_->pausedStation = st;
}

void Player::play_url(const std::string& url, const std::string& name) { d_->start_stream(url, name, ""); }

bool Player::play_file(const fs::path& file, std::string& err) {
    std::lock_guard<std::mutex> lk(d_->mu);
    d_->stop_locked();
    d_->pausedRadio = false;
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return err = "dosya bulunamadi", false;
    if (!playable_ext(U(file.filename()))) return err = "desteklenmeyen dosya (MP3/FLAC/WAV)", false;
    if (!d_->ensure_ctx(err)) return false;
    auto s = d_->new_session(Source::File, U(file.filename()), "");
    if (!s->rbOk) return err = "bellek ayrilamadi", false;
    s->np.state = State::Buffering;
    s->np.title = U(file.stem());
    s->fifo.close();  // dosyada ağ yok
    d_->cur = s;
    d_->decodeThread = std::thread([this, s, file] { d_->decode_loop(s, true, file); });
    return true;
}

void Player::stop() {
    std::lock_guard<std::mutex> lk(d_->mu);
    d_->stop_locked();
    d_->pausedRadio = false;
    d_->idle = NowPlaying{};
}

void Player::set_paused(bool paused) {
    std::unique_lock<std::mutex> lk(d_->mu);
    if (paused) {
        if (!d_->cur) return;
        if (d_->cur->np.source == Source::File) {
            d_->cur->paused = true;
            std::lock_guard<std::mutex> l2(d_->cur->mu);
            d_->cur->np.state = State::Paused;
            return;
        }
        // Radyo: akış kapanır (bant genişliği ve CPU sıfır), devamda canlı noktadan yeniden bağlanır.
        NowPlaying keep;
        {
            std::lock_guard<std::mutex> l2(d_->cur->mu);
            keep = d_->cur->np;
        }
        d_->stop_locked();
        keep.state = State::Paused;
        keep.error.clear();
        d_->idle = keep;
        d_->pausedRadio = !keep.stationId.empty();
        return;
    }
    if (d_->cur && d_->cur->paused) {
        d_->cur->paused = false;
        std::lock_guard<std::mutex> l2(d_->cur->mu);
        if (d_->cur->np.state == State::Paused) d_->cur->np.state = State::Playing;
        return;
    }
    if (d_->pausedRadio) {
        const Station st = d_->pausedStation;
        lk.unlock();
        play_station(st);
    }
}

void Player::set_volume(int percent) {
    percent = std::max(0, std::min(100, percent));
    d_->vol = percent;
    d_->gain->store(volume_gain(percent));
}

int Player::volume() const { return d_->vol.load(); }

NowPlaying Player::snapshot() const {
    std::lock_guard<std::mutex> lk(d_->mu);
    if (!d_->cur) return d_->idle;
    NowPlaying r;
    {
        std::lock_guard<std::mutex> l2(d_->cur->mu);
        r = d_->cur->np;
    }
    r.position = static_cast<double>(d_->cur->played.load()) / kRate;
    return r;
}

const char* state_name(State s) {
    switch (s) {
        case State::Idle: return "Durduruldu";
        case State::Connecting: return "Baglaniyor";
        case State::Buffering: return "Arabellege aliniyor";
        case State::Playing: return "Caliyor";
        case State::Paused: return "Duraklatildi";
        case State::Reconnecting: return "Yeniden baglaniyor";
        case State::Ended: return "Bitti";
        case State::Error: return "Hata";
    }
    return "";
}

} // namespace hl::music
