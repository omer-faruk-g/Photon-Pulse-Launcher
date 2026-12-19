// ui_icons.h — v3.6/v5.1 vektör ikonlar: emoji, yazı tipi ya da resim dosyası yerine ImDrawList çizgi/yay/çokgenleriyle
// çizilir; her boyutta keskindir ve vurgu rengini alır. Çizim 24x24'lük bir ızgarada tanımlıdır.
#pragma once
#include "imgui.h"

namespace hl::ui {

enum class Icon {
    None,
    Home,
    Play,
    Mods,
    Appearance,
    Friends,
    Settings,
    Account,
    Performance,
    Search,
    Download,
    Refresh,
    Copy,
    Paste,
    Check,
    Close,
    Warning,
    Shield,
    Lock,
    Folder,
    Link,
    Globe,
    Plus,
    Minus,
    ChevronDown,
    ChevronRight,
    Catalog,  // v4.1 Katalog Pazarı: üst üste üç kart
    // v5.1 görsel kimlik
    Sun,      // Sıcak Gün Işığı teması
    Moon,     // Sakin Gece teması
    Sword,    // PvP kategorisi
    Tree,     // Survival kategorisi
    Chip,     // donanım özeti
    Sparkle,  // karşılama sihirbazı
    Chart,    // kare süresi grafiği
    // v6.3 Pro Client
    Guard,     // PPL Guard: kalkan + büyüteç
    FairPlay,  // PPL Fair-Play: kalkan + terazi çizgisi
    Lan,       // LAN: üç düğümlü ağ
    // v7.3 Müzik Merkezi
    Music,     // çift sekizlik nota
    Pause,     // iki dikey çubuk
    Next,      // üçgen + çubuk (sonraki)
    Prev,      // çubuk + üçgen (önceki)
    Volume,    // hoparlör + iki dalga
    Mute,      // hoparlör + çarpı
    Radio,     // yayın kulesi: nokta + iki yay çifti
    Stop,      // dolu kare
    // v7.4
    Image,     // çerçeve + dağ + güneş (galeri)
    // v7.6 Spotify Connect
    Shuffle,   // kesişen iki ok
    Repeat,    // yuvarlatılmış döngü + iki ok ucu
    Count
};

// center: ikonun ortası, size: kenar uzunluğu (px). v5.1 tutarlı çizgi: 20 px ve üstünde 1,5 px, 14 px ve altında 2 px
// (arası doğrusal), 32 px üstü çizimlerde boyutla orantılı. thick: 1.7 = standart; başka değer oranla kalınlaştırır.
void draw_icon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 col, float thick = 1.7f);

// Satır içi ikon: geçerli imleç konumunda metin yüksekliğinde bir ikon yer kaplar (SameLine ile metinle birlikte).
void icon_inline(Icon icon, ImU32 col = 0, float size = 0);

} // namespace hl::ui
