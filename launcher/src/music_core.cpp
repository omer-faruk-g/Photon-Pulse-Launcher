// music_core.cpp — bkz. music_core.h
#include "music_core.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "json.h"
#include "platform.h"

namespace hl::music {

const std::vector<Station>& builtin_stations() {
    // Hepsi reklamsız, dinleyici destekli yayınlar; kişisel dinleme ücretsiz, telifsiz DEĞİL (video kaydında dikkat).
    static const std::vector<Station> k = {
        {"soma-fluid", "SomaFM Fluid", "lofi", "https://ice1.somafm.com/fluid-128-mp3", "https://somafm.com/fluid/"},
        {"soma-groovesalad", "SomaFM Groove Salad", "lofi", "https://ice1.somafm.com/groovesalad-128-mp3",
         "https://somafm.com/groovesalad/"},
        {"ilove-chillhop", "I Love Chillhop", "lofi", "https://streams.ilovemusic.de/iloveradio17.mp3",
         "https://www.iloveradio.de/"},
        {"nightride", "Nightride FM", "synthwave", "https://stream.nightride.fm/nightride.mp3", "https://nightride.fm/"},
        {"nightride-chillsynth", "Nightride Chillsynth", "synthwave", "https://stream.nightride.fm/chillsynth.mp3",
         "https://nightride.fm/"},
        {"soma-vaporwaves", "SomaFM Vaporwaves", "synthwave", "https://ice1.somafm.com/vaporwaves-128-mp3",
         "https://somafm.com/vaporwaves/"},
        {"nightride-darksynth", "Nightride Darksynth", "gaming", "https://stream.nightride.fm/darksynth.mp3",
         "https://nightride.fm/"},
        {"soma-defcon", "SomaFM DEF CON Radio", "gaming", "https://ice1.somafm.com/defcon-128-mp3",
         "https://somafm.com/defcon/"},
        {"soma-beatblender", "SomaFM Beat Blender", "gaming", "https://ice1.somafm.com/beatblender-128-mp3",
         "https://somafm.com/beatblender/"},
        {"soma-spacestation", "SomaFM Space Station", "focus", "https://ice1.somafm.com/spacestation-128-mp3",
         "https://somafm.com/spacestation/"},
        {"soma-dronezone", "SomaFM Drone Zone", "focus", "https://ice1.somafm.com/dronezone-128-mp3",
         "https://somafm.com/dronezone/"},
    };
    return k;
}

bool valid_station_id(const std::string& id) {
    if (id.empty() || id.size() > 48) return false;
    for (char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}

bool parse_stations(const std::string& text, std::vector<Station>& out, std::string& err) {
    out.clear();
    Json j;
    if (!json_parse(text, j, &err)) return false;
    static const char* kVibes[] = {"lofi", "synthwave", "gaming", "focus"};
    for (const Json& e : j["stations"].a) {
        Station s{e["id"].str(), e["name"].str(), e["vibe"].str(), e["url"].str(), e["homepage"].str()};
        if (!valid_station_id(s.id) || s.name.empty() || s.name.size() > 64) continue;
        if (s.url.rfind("https://", 0) != 0 || s.url.size() > 512) continue;
        if (!s.homepage.empty() && s.homepage.rfind("https://", 0) != 0) s.homepage.clear();
        if (std::find(std::begin(kVibes), std::end(kVibes), s.vibe) == std::end(kVibes)) s.vibe = "lofi";
        out.push_back(std::move(s));
    }
    if (out.empty()) {
        err = "gecerli istasyon yok";
        return false;
    }
    return true;
}

std::vector<Station> merge_stations(const std::vector<Station>& base, const std::vector<Station>& extra) {
    std::vector<Station> r = base;
    for (const Station& e : extra) {
        auto it = std::find_if(r.begin(), r.end(), [&](const Station& b) { return b.id == e.id; });
        if (it != r.end()) *it = e;
        else r.push_back(e);
    }
    return r;
}

const Station* find_station(const std::vector<Station>& list, const std::string& id) {
    for (const Station& s : list)
        if (s.id == id) return &s;
    return nullptr;
}

std::string icy_title(const std::string& meta) {
    static const char kKey[] = "StreamTitle='";
    const std::size_t a = meta.find(kKey);
    if (a == std::string::npos) return "";
    const std::size_t b = a + sizeof(kKey) - 1;
    std::size_t e = meta.find("';", b);
    if (e == std::string::npos) e = meta.rfind('\'');
    if (e == std::string::npos || e < b) e = meta.size();
    std::string t;
    for (std::size_t i = b; i < e && t.size() < 200; ++i) {
        const unsigned char c = static_cast<unsigned char>(meta[i]);
        if (c == 0) break;  // meta bloğu sıfırlarla doldurulur
        if (c >= 0x20 && c != 0x7f) t += static_cast<char>(c);
    }
    while (!t.empty() && t.back() == ' ') t.pop_back();
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    return t;
}

void split_artist_title(const std::string& t, std::string& artist, std::string& title) {
    const std::size_t d = t.find(" - ");
    if (d == std::string::npos) {
        artist.clear(), title = t;
        return;
    }
    artist = t.substr(0, d), title = t.substr(d + 3);
}

bool IcyDemux::feed(const std::uint8_t* p, std::size_t n, std::vector<std::uint8_t>& out) {
    if (metaint_ == 0) {
        out.insert(out.end(), p, p + n);
        return false;
    }
    bool changed = false;
    while (n > 0) {
        if (metaLeft_ == -1) {  // ses
            const std::size_t k = std::min(n, left_);
            out.insert(out.end(), p, p + k);
            p += k, n -= k, left_ -= k;
            if (left_ == 0) metaLeft_ = -2;
        } else if (metaLeft_ == -2) {  // uzunluk baytı
            metaLeft_ = static_cast<int>(*p) * 16;
            ++p, --n;
            meta_.clear();
            if (metaLeft_ == 0) metaLeft_ = -1, left_ = metaint_;
        } else {  // meta veri
            const std::size_t k = std::min(n, static_cast<std::size_t>(metaLeft_));
            meta_.append(reinterpret_cast<const char*>(p), k);
            p += k, n -= k, metaLeft_ -= static_cast<int>(k);
            if (metaLeft_ == 0) {
                const std::string t = icy_title(meta_);
                if (!t.empty() && t != title_) title_ = t, changed = true;
                metaLeft_ = -1, left_ = metaint_;
            }
        }
    }
    return changed;
}

bool ByteFifo::write(const std::uint8_t* p, std::size_t n) {
    std::unique_lock<std::mutex> lk(mu_);
    while (n > 0) {
        cv_.wait(lk, [&] { return closed_ || len_ < buf_.size(); });
        if (closed_) return false;
        const std::size_t cap = buf_.size();
        std::size_t k = std::min(n, cap - len_);
        const std::size_t tail = (head_ + len_) % cap;
        const std::size_t first = std::min(k, cap - tail);
        std::memcpy(buf_.data() + tail, p, first);
        std::memcpy(buf_.data(), p + first, k - first);
        len_ += k, p += k, n -= k;
        cv_.notify_all();
    }
    return true;
}

std::size_t ByteFifo::read(std::uint8_t* p, std::size_t n) {
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [&] { return closed_ || len_ > 0; });
    const std::size_t cap = buf_.size();
    const std::size_t k = std::min(n, len_);
    const std::size_t first = std::min(k, cap - head_);
    std::memcpy(p, buf_.data() + head_, first);
    std::memcpy(p + first, buf_.data(), k - first);
    head_ = (head_ + k) % cap, len_ -= k;
    cv_.notify_all();
    return k;
}

void ByteFifo::close() {
    std::lock_guard<std::mutex> lk(mu_);
    closed_ = true;
    cv_.notify_all();
}

bool ByteFifo::closed() const {
    std::lock_guard<std::mutex> lk(mu_);
    return closed_;
}

std::size_t ByteFifo::size() const {
    std::lock_guard<std::mutex> lk(mu_);
    return len_;
}

int reconnect_delay_ms(int attempt) {
    if (attempt < 0) attempt = 0;
    if (attempt >= 5) return 30000;
    return 1000 << attempt;
}

float volume_gain(int percent) {
    const float v = static_cast<float>(std::max(0, std::min(100, percent))) / 100.f;
    return v * v * v;
}

bool playable_ext(const std::string& f) {
    const std::size_t d = f.rfind('.');
    if (d == std::string::npos) return false;
    std::string e = f.substr(d + 1);
    for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == "mp3" || e == "flac" || e == "wav";
}


int step_index(int cur, int n, int dir) {
    if (n <= 0) return -1;
    if (cur < 0 || cur >= n) return dir < 0 ? n - 1 : 0;
    return ((cur + dir) % n + n) % n;
}

std::vector<fs::path> scan_folder(const fs::path& dir) {
    std::vector<fs::path> r;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return r;
    fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end && r.size() < 2000; it.increment(ec)) {
        if (it.depth() > 2) {
            it.disable_recursion_pending();
            continue;
        }
        std::error_code e2;
        if (it->is_regular_file(e2) && playable_ext(U(it->path().filename()))) r.push_back(it->path());
    }
    std::sort(r.begin(), r.end(), [](const fs::path& x, const fs::path& y) { return U(x.filename()) < U(y.filename()); });
    return r;
}

bool youtube_url_ok(const std::string& u) {
    for (const char* p : {"https://www.youtube.com/", "https://youtube.com/", "https://m.youtube.com/", "https://music.youtube.com/",
                          "https://youtu.be/"})
        if (u.rfind(p, 0) == 0 && u.size() < 500 && u.find_first_of(" \"'<>\\") == std::string::npos) return true;
    return false;
}

} // namespace hl::music
