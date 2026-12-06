// bgwatch.h — Oyun Modu çökme bekçisi. Oyun sert çökerse (TerminateProcess, JVM ölümü) engine.dll'in DllMain'i
// çalışmaz ve askıya alınan süreçler donuk kalır; bekçi bg_state.txt'den engine.dll (hybrid_bg_recover) ile geri alır.
// Launcher oyun açıkken kapanabildiği için bekçi ayrı süreçtir: aynı exe, "--watch <pid> <statePath>", pencere yok.
#pragma once
#include "platform.h"

namespace hl {

// bg_state.txt'deki süreçleri hemen geri alır (PID + oluşturma zamanı eşleşmeli).
// Dönüş: geri alınan sayısı; dosya yoksa 0; engine.dll/export yüklenemezse -1.
int bg_recover_now(const fs::path& statePath);

// Bekçi sürecini başlatır. Dönüş: bekçi PID'i ya da 0 (err dolu).
long bg_watch_spawn(long gamePid, const fs::path& statePath, std::string& err);

// "--watch" girişi: oyun bitene kadar bekler, sonra geri alır. Dönüş: süreç çıkış kodu.
int bg_watch_main();

} // namespace hl
