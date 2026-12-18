// discord_rpc.h — v7.4 Discord durum gösterimi (Rich Presence), SDK'sız: Discord masaüstü uygulamasının yerel IPC'si.
// Windows: \\.\pipe\discord-ipc-0..9, Linux/macOS: $XDG_RUNTIME_DIR | $TMPDIR | /tmp altında discord-ipc-0..9
// (Flatpak ve Snap yolları dahil). Çerçeve: [opcode u32 LE][uzunluk u32 LE][JSON]. El sıkışma op 0, komut op 1.
// Yalnızca launcher sürecinde, kendi iş parçacığında çalışır (oyun sürecine girmez, 0 FPS). Discord kapalıysa 30 sn'de
// bir sessizce yeniden dener. Uygulama kimliği: launcher.json discordAppId, yoksa derlemeye gömülü PPL_DISCORD_APP_ID.
#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace hl {

std::string discord_frame(std::uint32_t op, const std::string& json);  // ağ sırası değil, küçük uçlu
// SET_ACTIVITY gövdesi. details/state boşsa alan yazılmaz; start 0 ise zaman yazılmaz.
std::string discord_activity_json(long pid, const std::string& details, const std::string& state, long long start,
                                  const std::string& nonce);
std::string discord_clear_json(long pid, const std::string& nonce);
const char* discord_builtin_app_id();  // "" ya da derlemeye gömülü kimlik

class DiscordRpc {
public:
    DiscordRpc();
    ~DiscordRpc();
    void start(const std::string& appId);  // boş kimlik: kapalı
    void stop();
    // Durum: oyun açık (details "Minecraft 1.21.4 · Fabric", state "Kategori: PvP") ya da launcher'da.
    void set(const std::string& details, const std::string& state, long long startUnix);
    void clear();
    bool connected() const;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

} // namespace hl
