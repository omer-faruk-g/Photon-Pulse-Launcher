// viaproto.h — sunucu protokolü seçimi: ViaFabricPlus'ın hedef sürümü
// (<gameDir>/config/viafabricplus/settings.json, "selected-protocol-version").
// İstemci her zaman 1.21.7'dir; ViaFabricPlus yalnızca aynı ya da daha eski sunuculara bağlanmayı sağlar.
#pragma once
#include <string>

#include "platform.h"

namespace hl {

struct ProtoOption {
    const char* label;  // launcher'da görünen
    const char* name;   // ViaVersion ProtocolVersion.getName() (birebir)
};

inline constexpr ProtoOption kProtoOptions[] = {
    {"1.21.7 (yerel, çeviri yok)", "1.21.7-1.21.8"},
    {"1.21.6", "1.21.6"},
    {"1.21.5", "1.21.5"},
    {"1.21.4", "1.21.4"},
    {"1.21.2 - 1.21.3", "1.21.2-1.21.3"},
    {"1.21 - 1.21.1", "1.21-1.21.1"},
    {"1.20.5 - 1.20.6", "1.20.5-1.20.6"},
    {"1.20.3 - 1.20.4", "1.20.3-1.20.4"},
    {"1.20.2", "1.20.2"},
    {"1.20 - 1.20.1", "1.20-1.20.1"},
    {"1.19.4", "1.19.4"},
    {"1.18.2", "1.18.2"},
    {"1.17.1", "1.17.1"},
    {"1.16.4 - 1.16.5", "1.16.4-1.16.5"},
    {"1.12.2", "1.12.2"},
    {"1.8.x", "1.8.x"},
};
inline constexpr int kProtoCount = static_cast<int>(sizeof(kProtoOptions) / sizeof(kProtoOptions[0]));

bool        via_installed(const fs::path& gameDir);  // mods/ altında ViaFabricPlus-*.jar
std::string via_read(const fs::path& gameDir);       // dosyadaki değer; yoksa ""
// Yalnızca "selected-protocol-version" değerini değiştirir/ekler; dosyanın geri kalanı korunur.
bool via_write(const fs::path& gameDir, const std::string& name, std::string& err);
// Saf metin düzenleme (test edilebilir): json yoksa/boşsa yeni nesne.
std::string via_patch(const std::string& json, const std::string& name);

} // namespace hl
