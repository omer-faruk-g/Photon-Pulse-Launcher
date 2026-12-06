// lua_bridge.cpp — gömülü LuaJIT çalışma zamanı.
#include "lua_bridge.h"

#include <cstdio>
#include <cstring>
#include <lua.hpp>

namespace hybrid {
namespace {

// Gömülü script: CMake, scripts/boot.lua içeriğini derleme anında bu dosyaya yazar.
constexpr char kBootLua[] =
#include "boot_lua.inc"
    ;

// Tüm durum statik: heap'te sarmalayıcı nesne yok.
lua_State*    g_L        = nullptr;
std::uint8_t* g_shared   = nullptr;
std::size_t   g_capacity = 0;

// HUD metnini paylaşılan buffer'a kopyalar (Java tarafı aynı belleği okur, kopya yok).
void write_hud(const char* s, std::size_t n) {
    if (!g_shared || g_capacity <= kHudHeader) return;
    const std::size_t room = g_capacity - kHudHeader;
    if (n > room) n = room;  // taşmayı kes, asla buffer dışına yazma
    std::memcpy(g_shared + kHudHeader, s, n);
    const std::int32_t len = static_cast<std::int32_t>(n);
    std::memcpy(g_shared, &len, sizeof(len));  // x64 Windows little-endian
}

// Lua: engine.hud(metin) — HUD satırını ayarlar.
int l_hud(lua_State* L) {
    std::size_t n = 0;
    const char* s = luaL_checklstring(L, 1, &n);
    write_hud(s, n);
    return 0;
}

// Lua: engine.log(metin) — stdout'a önekli yazar ve hemen boşaltır.
int l_log(lua_State* L) {
    std::size_t n = 0;
    const char* s = luaL_checklstring(L, 1, &n);
    std::fwrite("[HybridEngine/native] ", 1, 22, stdout);
    std::fwrite(s, 1, n, stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
    return 0;
}

const luaL_Reg kEngineLib[] = {
    {"hud", l_hud},
    {"log", l_log},
    {nullptr, nullptr},
};

int fail(const char* prefix, const char* msg) {
    char tmp[240];
    const int n = std::snprintf(tmp, sizeof(tmp), "ERR:%s:%s", prefix, msg ? msg : "?");
    write_hud(tmp, n > 0 ? static_cast<std::size_t>(n) : 0);
    return -1;
}

} // namespace

int lua_boot(std::uint8_t* shared, std::size_t capacity) {
    g_shared   = shared;
    g_capacity = capacity;
    if (g_L) return 0;  // ikinci çağrı: zaten açık, yeniden tahsis etme

    g_L = luaL_newstate();
    if (!g_L) return fail("newstate", "bellek yok");
    luaL_openlibs(g_L);
    luaL_register(g_L, "engine", kEngineLib);  // global 'engine' tablosu
    lua_pop(g_L, 1);

    if (luaL_loadbuffer(g_L, kBootLua, sizeof(kBootLua) - 1, "=boot.lua") != 0 ||
        lua_pcall(g_L, 0, 0, 0) != 0) {
        const int rc = fail("boot", lua_tostring(g_L, -1));
        lua_pop(g_L, 1);
        return rc;
    }
    return 0;
}

lua_State* lua_state() { return g_L; }

void lua_shutdown() {
    if (g_L) {
        lua_close(g_L);
        g_L = nullptr;
    }
    g_shared   = nullptr;
    g_capacity = 0;
}

} // namespace hybrid
