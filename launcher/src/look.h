// look.h — v3.5 Görünüm (Skin & Pelerin) sekmesinin arayüz durumu. İşlemler page_look.cpp içinde.
#pragma once
#include <string>
#include <vector>

#include "skinlib.h"

namespace hl {

struct LookUi {
    bool inited = false;
    char pngPath[1024] = {0};
    char searchName[32] = {0};
    char label[48] = {0};       // kütüphanede görünen ad
    char keyBuf[128] = {0};     // MineSkin API anahtarı (isteğe bağlı)
    int  view = 0;              // 0: 3B, 1: 2B
    std::vector<SkinItem> lib;  // <mcDir>/photonpulse/skins
    std::vector<MsCape>   msCapes;
    bool msCapesLoaded = false;
    std::string status;
    // Geçerli skinin özeti her karede PNG kodlanmasın: ham pikseller değişince yeniden hesaplanır.
    std::string rawSha, pngSha;
    SignedTexture curSigned;  // pngSha için önbellekteki imzalı doku (yoksa geçersiz)
};

} // namespace hl
