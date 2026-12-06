// lua_bridge.h — LuaJIT durumunun tek sahibi.
// Kural: lua_State yalnızca init'te bir kez oluşturulur; kare döngüsünde tahsis yok.
#pragma once
#include <cstddef>
#include <cstdint>

struct lua_State;

namespace hybrid {

// Java'nın ayırdığı Direct ByteBuffer'ın yerleşimi (little-endian):
//   [0..3]  int32  HUD metninin bayt uzunluğu
//   [4..]   UTF-8  HUD metni (sonlandırıcı yok)
constexpr std::size_t kHudHeader = 4;

// Paylaşılan belleği bağlar ve gömülü boot.lua'yı çalıştırır.
// Dönüş: 0 = başarı, <0 = hata (hata metni buffer'a "ERR:" önekiyle yazılır).
int  lua_boot(std::uint8_t* shared, std::size_t capacity);
void lua_shutdown();

// Açık lua_State (yoksa nullptr). Boot'tan sonra yalnızca kontrolcü worker'ı kullanır.
lua_State* lua_state();

} // namespace hybrid
