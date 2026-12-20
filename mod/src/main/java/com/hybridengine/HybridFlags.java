package com.hybridengine;

/**
 * Mixin'lerin okuduğu paylaşılan durum. Aksi belirtilmedikçe yalnızca render thread'i yazar ve okur
 * (istemci tick'i de render thread'inde çalışır). Tahsis yok: hepsi ilkel alan ya da sabit dizi.
 */
public final class HybridFlags {
    private HybridFlags() {}

    // ---- Özellik anahtarları (hybridengine.properties, yalnızca açılışta yazılır) ----
    public static boolean entityCull = true;      // 3: AVX2 toplu entity frustum
    public static boolean tickFreeze = true;      // 4: görüş dışı entity tick dondurma
    public static boolean blockEntityCull = true; // 5: block entity mesafe + frustum budama
    public static boolean itemShadow = true;      // 6: yer item gölgesi kapalı
    public static boolean glint = true;           // 10: uzak entity glint budama
    public static boolean particles = true;       // 7: parçacık / yağmur kesici
    public static boolean leafCull = true;        // 8: yaprak-yaprak iç yüzey eleme
    public static boolean soundLimit = true;      // 11: aynı sesin aynı tick'te tekrarı sınırı
    public static boolean packetStats = true;     // 12: netty paket sayaçları
    public static boolean farFlatLight = true;    // 6.3: baskı >= 2'de uzak section'lar düz ışıkla derlenir (Sodium)
    public static boolean hiz = false;            // 6.1: GPU Hi-Z section occlusion (Sodium, GL 4.3)
    public static boolean farFlatTexture = true;  // uzak bloklar en küçük mip'ten (ortalama renk), Sodium shader yaması
    public static float farFlatTextureDist = 24f; // blok
    public static boolean playerCull = true;      // diğer oyuncular: AVX2 frustum + Sodium section görünürlüğü
    public static boolean playerParticles = true; // oyuncu kaynaklı parçacıklar oluşturulmadan kesilir
    public static boolean playerParticlesSelf = false;    // true: kendi parçacıkların da kesilir
    public static boolean playerParticlesPackets = true;  // sunucunun oyuncu kutusu yakınına gönderdiği parçacıklar da
    public static boolean capeFreeze = true;      // pelerin ve elytra kanatları sabit pozda (salınım hesabı yok)
    public static boolean playerLod = true;       // 7.1.1: uzak oyuncuda pelerin/ok/papağan, isim etiketi, gölge yok
    public static boolean beInstancing = true;    // 7.5: kapalı sandıklar instanced (BeInstancer)
    public static boolean itemClump = true;       // 7.5: yığılmış yer eşyası / XP küresi çizim sınırı (ItemClump)
    public static boolean mobLod = true;          // 7.5: uzak mob zırh/eldeki eşya/isim/gölge (MobLod)
    public static boolean mobInstancing = true;   // 7.8: mob gövdeleri model + doku başına tek instanced çizim (MobInstancer)
    /** 7.5 sayaçları (render thread): instanced çizilen sandık, yığından atlanan eşya, LOD'un kestiği mob. */
    public static int beInstanced, clumpSkipped, mobLodCut;
    /** 7.1.1: LOD'un en az bir parçasını kestiği oyuncu çizimi sayısı (render thread). */
    public static long playerLodCut;

    /** 6.1 sayaçları (render thread): test edilen, gizli bulunan, çizilmeyen section, ertelenen rebuild. */
    public static int hizTested, hizHidden, hizSkipped, hizDeferred;

    /** 6.3: düz ışıkla derlenen blok sayısı (Sodium derleme thread'leri yazar; tahsissiz LongAdder). */
    public static final java.util.concurrent.atomic.LongAdder farFlatBlocks = new java.util.concurrent.atomic.LongAdder();
    private static final double FAR_FLAT_SQ = 24.0 * 24.0;

    /**
     * Sodium derleme thread'inden: bu blok uzak (section merkezi kameradan > 24 blok) ve baskı >= 2 ise true.
     * Kamera konumu Render thread'inden yazılır; yarış zararsız (en kötü ihtimalle sınırdaki section bir karar kayar).
     */
    public static boolean farFlat(int x, int y, int z) {
        if (!farFlatLight || pressure < 2) return false;
        double dx = (x & ~15) + 8 - camX, dy = (y & ~15) + 8 - camY, dz = (z & ~15) + 8 - camZ;
        if (dx * dx + dy * dy + dz * dz <= FAR_FLAT_SQ) return false;
        farFlatBlocks.increment();
        return true;
    }

    // ---- Kare durumu ----
    /** Baskı 0-3 (controller.lua). Her dünya karesinde ctlState'ten okunur. */
    public static int pressure;
    /** Dünya karesi sayacı: her karenin sonunda artar. */
    public static long frame = 1;
    /** İstemci tick sayacı (20 Hz). */
    public static int tick;
    /** Bu kare için AVX2 maskesi geçerli mi (AFTER_SETUP'ta kurulur, kare sonunda düşer). */
    public static boolean cullValid;
    /** Şu an çizilen entity kameraya uzak mı (glint budama; EntityRenderDispatcher.render içinde geçerli). */
    public static boolean farEntity;

    /** Frustum: 6 düzlem x (nx, ny, nz, d), kamera-göreli koordinatlar; içeride n·p + d >= 0. */
    public static final float[] planes = new float[24];
    public static double camX, camY, camZ;
    public static boolean planesValid;

    // ---- 10 s'lik log sayaçları (render thread) ----
    public static int cullBoxes, cullHidden, frozen, beSkipped, particlesDropped, soundsDropped;
    /** Oyuncu kesme: section grafiğine göre gizlenen oyuncu çizimi, kesilen oyuncu parçacığı / yayıcı / paket. */
    public static int playerHidden, playerParticlesDropped;
    /** ParticleEngine tick sonunda hesaplanan toplam parçacık sayısı. */
    public static int particleCount;
}
