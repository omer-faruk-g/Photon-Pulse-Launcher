// lanshare.cpp — bkz. lanshare.h
#include "lanshare.h"

#include <chrono>

namespace hl {

bool valid_join_address(const std::string& a) {
    const std::size_t c = a.rfind(':');
    if (c == std::string::npos || c == 0 || a.size() > 80) return false;
    const std::string host = a.substr(0, c), port = a.substr(c + 1);
    if (host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") != std::string::npos ||
        host.front() == '-' || host.front() == '.')
        return false;
    if (port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos) return false;
    const int p = std::stoi(port);
    return p >= 1 && p <= 65535;
}

void LanShare::set(const ShareStatus& s) {
    {
        std::lock_guard<std::mutex> l(m_);
        st_ = s;
    }
    ++gen_;
}

ShareStatus LanShare::status() const {
    ShareStatus s;
    {
        std::lock_guard<std::mutex> l(m_);
        s = st_;
    }
    if (s.relay && s.state == ShareState::Shared) s.relayGuests = relay_.status().guests;
    return s;
}

void LanShare::share(const LanWorld& world, const std::string& manualAddress) {
    stop();
    stop_ = false;
    ShareStatus s;
    s.state = ShareState::Opening;
    s.world = world;
    set(s);
    th_ = std::thread([this, world, manualAddress] { run(world, manualAddress, ""); });
}

void LanShare::share_relay(const LanWorld& world, const std::string& relayUrl) {
    stop();
    stop_ = false;
    ShareStatus s;
    s.state = ShareState::Opening;
    s.relay = true;
    s.world = world;
    set(s);
    th_ = std::thread([this, world, relayUrl] { run(world, "", relayUrl); });
}

void LanShare::stop() {
    stop_ = true;
    cv_.notify_all();
    if (th_.joinable()) th_.join();
    if (status().state != ShareState::Idle) set(ShareStatus{});
}

void LanShare::run(LanWorld world, std::string manual, std::string relayUrl) {
    ShareStatus s;
    s.world = world;
    if (!relayUrl.empty()) {
        s.relay = true;
        relay_.start(relayUrl, world.port);
        RelayHost::Status r;
        for (;;) {  // bağlanma en çok ~15 sn (WebSocket zaman aşımı)
            r = relay_.status();
            if (r.state != RelayHost::State::Connecting || stop_) break;
            std::unique_lock<std::mutex> l(m_);
            cv_.wait_for(l, std::chrono::milliseconds(100), [this] { return stop_.load(); });
        }
        if (stop_) return relay_.stop();
        if (r.state != RelayHost::State::Live) {
            relay_.stop();
            s.state = ShareState::Failed;
            s.err = r.err.empty() ? "PPL Röle'ye bağlanılamadı" : r.err;
            return set(s);
        }
        s.relayCode = r.code;
    } else if (!manual.empty()) {
        if (!valid_join_address(manual)) {
            s.state = ShareState::Failed;
            s.err = "Elle girilen adres geçersiz (ör. 85.100.20.30:25565)";
            return set(s);
        }
        s.map.method = "manual";
        s.map.internalPort = world.port;
        const std::size_t c = manual.rfind(':');
        s.map.externalIp = manual.substr(0, c);
        s.map.externalPort = std::stoi(manual.substr(c + 1));
    } else if (!portmap_open(world.port, s.map, s.fail, s.err)) {
        s.state = ShareState::Failed;
        return set(s);
    }
    s.state = ShareState::Shared;
    set(s);

    // Yenileme (kiranın yarısında) ve dünya kapanma denetimi; 1 sn'lik uyumalarla (CPU ~0).
    const int renewEvery = !s.relay && s.map.leaseSec > 0 ? s.map.leaseSec / 2 : 0;
    auto lastRenew = std::chrono::steady_clock::now();
    auto lastSeen = lastRenew;
    while (!stop_) {
        {
            std::unique_lock<std::mutex> l(m_);
            cv_.wait_for(l, std::chrono::seconds(1), [this] { return stop_.load(); });
        }
        if (stop_) break;
        const auto now = std::chrono::steady_clock::now();
        bool alive = false;
        for (const auto& w : watch_.worlds())
            if (w.local && w.port == world.port) alive = true;
        if (alive) lastSeen = now;
        if (s.relay && relay_.status().state == RelayHost::State::Failed) {
            ShareStatus f = s;
            f.state = ShareState::Failed;
            f.err = relay_.status().err;
            relay_.stop();
            return set(f);
        }
        if (now - lastSeen > std::chrono::seconds(10)) {  // dünya kapandı ya da oyun çıktı
            if (s.relay) relay_.stop();
            else portmap_close(s.map);
            ShareStatus idle;
            idle.err = "Dünya kapandı; paylaşım durduruldu";
            return set(idle);
        }
        if (renewEvery && now - lastRenew > std::chrono::seconds(renewEvery)) {
            std::string err;
            if (!portmap_renew(s.map, err)) {
                s.err = "Port eşlemesi yenilenemedi: " + err;
                set(s);
            }
            lastRenew = now;
        }
    }
    if (s.relay) relay_.stop();
    else portmap_close(s.map);
}

} // namespace hl
