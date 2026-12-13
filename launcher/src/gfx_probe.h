// gfx_probe.h — v5.0 Vulkan yoklaması, launcher'ın kendi alt sürecinde (HybridLauncher --gfx-probe <çıktı.json>).
// Bozuk bir sürücü yoklamada çökerse yalnızca alt süreç ölür; launcher "Vulkan kullanılamıyor" kaydeder.
// Açılışta bir kez, arka plan thread'inde çalışır (arayüzü bekletmez); sonuç veri klasöründe (platform.h data_dir) gfx-probe.json.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

#include "gfx_select.h"

namespace hl {

// main(): "--gfx-probe <yol>" ile çağrılınca yoklar, JSON yazar ve çıkış kodunu döndürür (0 = yazıldı).
int gfx_probe_child(const fs::path& out);

// Alt süreci başlatır, en çok timeoutMs bekler ve sonucu okur (çökme/zaman aşımı: status 100).
GfxProbe gfx_probe_run(int timeoutMs = 5000);

// Arka plan yoklaması: start() bir kez, done()/result() her karede okunabilir.
class GfxProbeTask {
public:
    void start(std::function<void()> wake);
    bool done() const { return st_->done.load(); }
    GfxProbe result() const {
        std::lock_guard<std::mutex> l(st_->m);
        return st_->probe;
    }

private:
    struct State {
        std::atomic<bool> done{false}, started{false};
        mutable std::mutex m;
        GfxProbe probe;
    };
    std::shared_ptr<State> st_ = std::make_shared<State>();
};

} // namespace hl
