// quickplay.h — v4.0 Hızlı Sunucu Girişi (Direct Launch) ve tek tuşlu sunucu komutları.
// Doğrudan giriş Minecraft'ın kendi --quickPlayMultiplayer argümanıdır (1.20+, mod gerekmez). Kısa komutlar ve
// Mod FPS Analizi seçimi OYNA'da hybridengine.properties'e yazılır; mod yalnızca tanımlı tuşlara bakar.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "category.h"

namespace hl {

// "play.example.net" -> "play.example.net:25565" değil: quickPlay portsuz adresi de kabul eder (SRV kaydı çalışsın).
// Baştaki/sondaki boşluk kırpılır, küçük harfe çevrilir. Geçersizse "".
std::string normalize_server_addr(const std::string& in);

// Yalnızca anahtar ve komutu geçerli satırlar, sırayla quick.1 .. quick.N (en fazla kMaxQuick).
// Hiç komut yoksa quick.count=0: mod QuickCommands sınıfını yüklemez (oyunda sıfır iş).
std::vector<std::pair<std::string, std::string>> quick_props(const std::vector<QuickCmd>& cmds, bool analysis);

// Varsayılan öneriler (tuş atanmamış): kullanıcı tuş seçince etkin olur.
std::vector<QuickCmd> quick_defaults();

} // namespace hl
