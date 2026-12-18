/* miniaudio_impl.c — v7.3 Müzik Merkezi: miniaudio'nun tek derleme birimi. Yalnızca çalma + çözme derlenir
   (kodlayıcı, ses üretici, motor/düğüm grafiği, kaynak yöneticisi yok) ki exe küçük kalsın. Arka uçlar çalışma anında
   yüklenir (Windows WASAPI, macOS CoreAudio, Linux PulseAudio/PipeWire/ALSA); ek DLL gerekmez. */
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
