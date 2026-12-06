// controller.cpp — SPSC halka -> LuaJIT adım fonksiyonu -> durum buffer'ı (LOD).
#include "controller.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#include <lua.hpp>

#include "frame_stats.h"
#include "lua_bridge.h"
#include "ring.h"

namespace hybrid {
namespace {

// Gömülü script: CMake, scripts/controller.lua içeriğini derleme anında bu dosyaya yazar.
constexpr char kControllerLua[] =
#include "controller_lua.inc"
    ;

// Worker'ın tüketme aralığı: ~60 Hz. Kare başına JNI çağrısı yok; Java yalnızca halkaya yazar.
constexpr auto kPollInterval = std::chrono::milliseconds(16);

std::uint8_t*     g_ring      = nullptr;
std::size_t       g_ringBytes = 0;
std::uint8_t*     g_state     = nullptr;
int               g_stepRef   = LUA_NOREF;  // adım fonksiyonunun registry referansı
std::thread       g_worker;
std::atomic<bool> g_running{false};
FrameStats        g_stats(kStatsWindowMs);  // yalnızca worker (veya attach/drain çağıran tek tüketici) kullanır

std::int32_t* state_i32(std::size_t off) { return reinterpret_cast<std::int32_t*>(g_state + off); }

void store_f32(std::size_t off, float f) {
    std::uint32_t bits;
    std::memcpy(&bits, &f, sizeof(bits));
    __atomic_store_n(reinterpret_cast<std::uint32_t*>(g_state + off), bits, __ATOMIC_RELAXED);
}

// Seqlock yazımı (tek yazar): seq tek -> alanlar -> seq çift. Okuyucu iki seq farklıysa kopyayı atar.
void publish_stats(const FrameStatsOut& s) {
    std::int32_t* seq = state_i32(kCtlStatSeq);
    const std::int32_t q = __atomic_load_n(seq, __ATOMIC_RELAXED);
    __atomic_store_n(seq, q + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);  // tek seq, alanlardan önce görünür
    store_f32(kCtlP50, s.p50_ms);
    store_f32(kCtlP99, s.p99_ms);
    store_f32(kCtlMax, s.max_ms);
    store_f32(kCtlFps, s.avg_fps);
    store_f32(kCtlLow1, s.low1_ms);
    __atomic_store_n(seq, q + 2, __ATOMIC_RELEASE);
}

void publish(std::int32_t lod, double ema, std::int32_t frames, std::int32_t pressure) {
    __atomic_store_n(state_i32(kCtlPressure), pressure, __ATOMIC_RELEASE);  // bağımsız alan, tek okuma
    std::uint64_t bits;
    std::memcpy(&bits, &ema, sizeof(bits));
    __atomic_store_n(reinterpret_cast<std::uint64_t*>(g_state + kCtlEma), bits, __ATOMIC_RELAXED);
    __atomic_store_n(state_i32(kCtlFrames), frames, __ATOMIC_RELAXED);
    __atomic_store_n(state_i32(kCtlLod), lod, __ATOMIC_RELEASE);  // son yazılan: ema/frames ile birlikte görünür
}

void worker_loop() {
    while (g_running.load(std::memory_order_acquire)) {
        if (controller_drain_once() < 0) break;  // Lua hatası: durum buffer'ında error kodu var
        std::this_thread::sleep_for(kPollInterval);
    }
}

} // namespace

int controller_attach(std::uint8_t* ring, std::size_t ringBytes, std::uint8_t* state, std::size_t stateBytes) {
    lua_State* L = lua_state();
    if (!L) return -1;
    if (g_running.load(std::memory_order_acquire)) return -5;
    if (!SpscRing(ring, ringBytes).valid()) return -2;
    if (!state || (reinterpret_cast<std::uintptr_t>(state) & 63) != 0 || stateBytes < kControllerStateBytes)
        return -3;

    if (luaL_loadbuffer(L, kControllerLua, sizeof(kControllerLua) - 1, "=controller.lua") != 0 ||
        lua_pcall(L, 0, 1, 0) != 0 || !lua_isfunction(L, -1)) {
        std::fprintf(stderr, "[HybridEngine/native] controller.lua: %s\n",
                     lua_isstring(L, -1) ? lua_tostring(L, -1) : "fonksiyon donmedi");
        lua_pop(L, 1);
        return -4;
    }
    if (g_stepRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, g_stepRef);  // yeniden bağlama: eski durumu bırak
    g_stepRef   = luaL_ref(L, LUA_REGISTRYINDEX);
    g_ring      = ring;
    g_ringBytes = ringBytes;
    g_state     = state;
    std::memset(g_state, 0, kCtlBgThrottled);  // bg sayaçları bgthrottle'ın: dokunma
    g_stats.reset();
    return 0;
}

int controller_drain_once() {
    lua_State* L = lua_state();
    if (!L || g_stepRef == LUA_NOREF) return -1;

    SpscRing r(g_ring, g_ringBytes);
    std::int32_t lod = __atomic_load_n(state_i32(kCtlLod), __ATOMIC_RELAXED);  // yazarı biziz
    std::int32_t frames = __atomic_load_n(state_i32(kCtlFrames), __ATOMIC_RELAXED);
    std::int32_t pressure = __atomic_load_n(state_i32(kCtlPressure), __ATOMIC_RELAXED);
    double ema = 0.0;
    int err = 0;

    const std::uint32_t n = r.drain([&](const RingRecord& rec) {
        if (err) return;  // hata sonrası kalan kayıtlar yalnızca tüketilir
        if (rec.type == kRecFrameMs) {
            FrameStatsOut s;
            if (g_stats.add(rec.value, s)) publish_stats(s);
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, g_stepRef);
        lua_pushinteger(L, rec.type);
        lua_pushinteger(L, rec.a);
        lua_pushnumber(L, rec.value);
        if (lua_pcall(L, 3, 3, 0) != 0) {
            std::fprintf(stderr, "[HybridEngine/native] controller adim hatasi: %s\n", lua_tostring(L, -1));
            lua_pop(L, 1);
            err = -2;
            return;
        }
        lod = static_cast<std::int32_t>(lua_tointeger(L, -3));
        ema = lua_tonumber(L, -2);
        pressure = static_cast<std::int32_t>(lua_tointeger(L, -1));
        lua_pop(L, 3);
        ++frames;
    });

    if (err) {
        __atomic_store_n(state_i32(kCtlError), err, __ATOMIC_RELEASE);
        return err;
    }
    if (n) publish(lod, ema, frames, pressure);
    return static_cast<int>(n);
}

int controller_run() {
    if (g_stepRef == LUA_NOREF) return -1;
    if (g_running.exchange(true, std::memory_order_acq_rel)) return -5;
    g_worker = std::thread(worker_loop);  // thread başlatma, attach'teki yazımlar için happens-before sağlar
    return 0;
}

void controller_stop() {
    g_running.store(false, std::memory_order_release);
    if (g_worker.joinable()) g_worker.join();
    lua_State* L = lua_state();
    if (L && g_stepRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, g_stepRef);
    g_stepRef = LUA_NOREF;
    g_ring    = nullptr;
    g_state   = nullptr;
}

} // namespace hybrid
