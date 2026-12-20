package com.hybridengine.core;

/**
 * 7.8 dinamik çözünürlük kararı (saf mantık, Minecraft'tan bağımsız; CoreTest sınar).
 * <p>
 * Her kare {@link #frame} ile kare süresi (ms) verilir. GPU zaman sorgusu darboğazı güvenilir göstermez (GPU CPU'yu
 * beklerken geçen süre de ölçüme girer), bu yüzden karar kapalı döngüyle alınır:
 * <ul>
 *   <li>Kare hedefin %5 üstündeyse ölçek, piksel sayısı kare süresiyle orantılı varsayılarak
 *   {@code sqrt(hedef * 0.92 / kare)} oranında, en az bir {@link #STEP} düşer ve bu bir <b>deneme</b> olur.</li>
 *   <li>Deneme oturunca ({@link #SETTLE_MS}) kare en az %3 kısalmadıysa darboğaz GPU'da değildir: ölçek geri alınır ve
 *   düşüş bir süre ({@link #BLOCK_MS}, her boşa denemede iki katı, en çok {@link #BLOCK_MAX_MS}) denenmez.
 *   Böylece CPU darboğazında görüntü boş yere bulanıklaşmaz.</li>
 *   <li>Kare hedefin %80'inden kısaysa ölçek en çok {@link #UP_EVERY_MS} aralıkla bir basamak yükselir.</li>
 *   <li>VSync ya da FPS sınırı kare süresini hedefe sabitler (boşta bekleme ölçüme girer, %80 altı hiç görülmez). Bu
 *   yüzden kare hedefi tutuyorsa {@link #UP_PROBE_MS} aralıkla bir basamak yukarı <b>denenir</b>; hedef kaçarsa geri
 *   alınır ve yukarı deneme bir süre (her boşa denemede iki katı) yapılmaz.</li>
 * </ul>
 * Tavan elle seçilen ölçektir (render.scale), taban {@code render.dynamicMin}. Her değişiklik ölçekli hedefi yeniden
 * boyutlandırdığından ölçek yalnızca {@link #STEP} katlarında ve histerezisle oynar.
 */
public final class DynResPolicy {
    public static final int STEP = 5;
    public static final long SETTLE_MS = 500, UP_EVERY_MS = 1500, UP_PROBE_MS = 5000, BLOCK_MS = 10_000, BLOCK_MAX_MS = 60_000;
    public static final int DEFAULT_MIN = 50;
    private static final int MIN_SAMPLES = 15;
    private static final double ALPHA = 0.15;  // EMA

    private int max = 100, min = DEFAULT_MIN;
    private double targetMs = 1000.0 / 60.0;
    private int scale = 100;
    private double frameEma = -1;
    private int samples;
    private long lastChange = Long.MIN_VALUE / 2, blockUntil = Long.MIN_VALUE / 2, block = BLOCK_MS;
    private long upBlockUntil = Long.MIN_VALUE / 2, upBlock = 2 * BLOCK_MS;
    private int probing;  // 0 yok, -1 aşağı deneme, +1 yukarı deneme
    private static final int DOWN = -1, UP = 1;
    private int probeFrom;
    private double probeFrame;
    /** Sayaçlar (günlük / SelfTest). */
    public int drops, rises, reverts;

    public DynResPolicy configure(int max, int min, double targetFps) {
        this.max = clamp(max, 5, 100);
        this.min = clamp(Math.min(min, this.max), 5, 100);
        this.targetMs = 1000.0 / Math.max(10.0, Math.min(1000.0, targetFps));
        scale = clamp(scale, this.min, this.max);
        return this;
    }

    /** Ayar ya da dünya değişti: tavandan yeniden başla. */
    public void reset() {
        scale = max;
        frameEma = -1;
        samples = 0;
        probing = 0;
        lastChange = blockUntil = upBlockUntil = Long.MIN_VALUE / 2;
        block = BLOCK_MS;
        upBlock = 2 * BLOCK_MS;
    }

    public int scale() {
        return scale;
    }

    public int max() {
        return max;
    }

    public double targetMs() {
        return targetMs;
    }

    public double frameMs() {
        return frameEma;
    }

    /** Ölçek düşüşü şu an engelli mi (son deneme kazanç getirmedi: CPU darboğazı). */
    public boolean cpuBound(long nowMs) {
        return nowMs < blockUntil;
    }

    /** @return bu karede ölçek değiştiyse true. */
    public boolean frame(double frameMs, long nowMs) {
        if (!(frameMs > 0) || frameMs > 1000) return false;  // duraklama / yükleme ekranı
        frameEma = frameEma < 0 ? frameMs : frameEma + ALPHA * (frameMs - frameEma);
        samples++;
        long since = nowMs - lastChange;
        if (samples < MIN_SAMPLES || since < SETTLE_MS) return false;  // yeni ölçekte ölçüm otursun
        if (probing == DOWN) {
            probing = 0;
            if (frameEma > probeFrame * 0.97) {  // düşük çözünürlük işe yaramadı
                reverts++;
                blockUntil = nowMs + block;
                block = Math.min(BLOCK_MAX_MS, block * 2);
                return set(probeFrom, nowMs);
            }
            block = BLOCK_MS;  // kazanç var: GPU darboğazı doğrulandı
        } else if (probing == UP) {
            probing = 0;
            if (frameEma > targetMs * 1.05) {  // yüksek çözünürlük hedefi kaçırdı
                reverts++;
                upBlockUntil = nowMs + upBlock;
                upBlock = Math.min(BLOCK_MAX_MS, upBlock * 2);
                return set(probeFrom, nowMs);
            }
            upBlock = 2 * BLOCK_MS;
        }
        if (frameEma > targetMs * 1.05 && scale > min && nowMs >= blockUntil) {
            int want = (int) Math.floor(scale * Math.sqrt(targetMs * 0.92 / frameEma) / STEP) * STEP;
            probing = DOWN;
            probeFrom = scale;
            probeFrame = frameEma;
            drops++;
            return set(Math.max(min, Math.min(scale - STEP, want)), nowMs);
        }
        if (frameEma < targetMs * 0.8 && scale < max && since >= UP_EVERY_MS) {
            rises++;
            return set(Math.min(max, scale + STEP), nowMs);
        }
        if (frameEma <= targetMs * 1.02 && scale < max && since >= UP_PROBE_MS && nowMs >= upBlockUntil) {
            rises++;
            probing = UP;
            probeFrom = scale;
            return set(Math.min(max, scale + STEP), nowMs);
        }
        return false;
    }

    private boolean set(int next, long nowMs) {
        if (next == scale) return false;
        scale = next;
        lastChange = nowMs;
        samples = 0;
        frameEma = -1;
        return true;
    }

    private static int clamp(int v, int lo, int hi) {
        return Math.max(lo, Math.min(hi, v));
    }
}
