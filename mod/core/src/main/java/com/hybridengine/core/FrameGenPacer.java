package com.hybridengine.core;

/**
 * 7.8.1 kare üretimi bütçesi (saf mantık, Minecraft'tan bağımsız; CoreTest sınar). VSync ya da sunum sınırı açıkken
 * ekran saniyede en çok Hz kare gösterir. Oyun bundan yavaşsa bazı ekran yenilemeleri önceki kareyi tekrarlar; ek kare
 * yalnızca bu boş yenilemelere konur:
 * <ul>
 *   <li>Oyun ekran hızına yetişiyorsa ({@link #ENTER} altı) boş yenileme yoktur: ek kare ve kopya yok, maliyet sıfır.</li>
 *   <li>Yetişemiyorsa kare başına {@code süre / periyot - 1} ek kare kredisi birikir. Gerçek + ek kare toplamı Hz'i
 *   aşmaz ({@link #FILL} pay bırakır), böylece swap kuyruğu dolup gerçek kareyi bekletmez.</li>
 *   <li>Bazı sürücüler swap'ı bir sonraki yenilemeye kadar bekletir; orada ek kare gerçek kareyi geciktirir. Bu yüzden
 *   her açılış bir <b>denemedir</b>: gerçek kare aralığı ek karesiz ölçüme göre {@link #MAX_COST} katını aşarsa kare
 *   başına ek kare sınırı düşürülür, 1'de de olmazsa bir süre (her boşa denemede iki katı) kapatılır.</li>
 * </ul>
 * Tahsis yok.
 */
public final class FrameGenPacer {
    public static final double ENTER = 1.08, EXIT = 1.03, MAX_COST = 1.08, FILL = 0.95, DRIFT = 1.20;
    private static final double ABORT = 1.25;  // bariz yavaşlama: denemenin sonunu bekleme
    public static final int BASE_FRAMES = 30, WARMUP = 10, TRIAL_FRAMES = 60, ABORT_FRAMES = 12;
    public static final long BLOCK_NS = 30_000_000_000L, BLOCK_MAX_NS = 600_000_000_000L;
    public static final long RECHECK_NS = 30_000_000_000L, RECHECK_MAX_NS = 300_000_000_000L, DRIFT_MIN_NS = 5_000_000_000L;
    private static final double HITCH_NS = 250_000_000.0;  // takılma / duraklama: ölçüme girmez
    private static final double ALPHA = 0.15;

    private static final int OFF = 0, TRIAL = 1, RUN = 2;

    private int maxExtra = 1, level = 1;
    private double period = 1e9 / 60;
    private int state = OFF, frames;
    private double sum, base, runBase, ema, credit;
    private long last, stateAt, blockUntil, block = BLOCK_NS, recheck = RECHECK_NS;
    /** Sayaçlar (günlük / SelfTest). */
    public int trials, failures;

    /** Değer değişmediyse ucuz; değiştiyse baştan ölçülür. */
    public void configure(int maxExtra, double periodNs) {
        int m = Math.max(1, maxExtra);
        if (m == this.maxExtra && Math.abs(periodNs - period) < 1000) return;
        this.maxExtra = m;
        period = periodNs;
        reset();
    }

    /** Menü, dünya değişimi, aç/kapa: ölçüm baştan (engel ve bekleme süreleri de sıfırlanır). */
    public void reset() {
        level = maxExtra;
        block = BLOCK_NS;
        recheck = RECHECK_NS;
        blockUntil = 0;
        last = 0;
        enter(OFF, 0);
    }

    /** Ek kare gerekiyor mu (kare kopyaları alınsın mı)? */
    public boolean engaged() {
        return state != OFF;
    }

    /** Her gerçek karenin başında bir kez: bu karede sunulacak ek kare sayısı. */
    public int begin(long now) {
        double d = last == 0 ? 0 : now - last;
        last = now;
        if (d <= 0 || d > HITCH_NS) return 0;
        frames++;
        switch (state) {
            case OFF -> {
                sum += d;
                if (frames < BASE_FRAMES) return 0;
                base = sum / frames;
                if (base > period * ENTER && now >= blockUntil) {
                    trials++;
                    ema = base;
                    enter(TRIAL, now);
                } else {
                    enter(OFF, now);  // yeni pencere
                }
                return 0;
            }
            case TRIAL -> {
                if (frames > WARMUP) sum += d;
                int n = frames - WARMUP;
                if (n >= TRIAL_FRAMES || (n >= ABORT_FRAMES && sum / n > base * ABORT)) {
                    double on = sum / n;
                    if (on > base * MAX_COST) {
                        failures++;
                        if (level > 1) {
                            level--;
                        } else {
                            level = maxExtra;
                            blockUntil = now + block;
                            block = Math.min(block * 2, BLOCK_MAX_NS);
                        }
                        enter(OFF, now);
                        return 0;
                    }
                    block = BLOCK_NS;
                    runBase = ema = on;
                    double c = credit;
                    enter(RUN, now);
                    credit = c;
                }
            }
            default -> {
                long ran = now - stateAt;
                if (ema < period * EXIT) {  // ekran hızına yetişti: boş yenileme kalmadı
                    enter(OFF, now);
                    return 0;
                }
                boolean drift = ran > DRIFT_MIN_NS && (ema > runBase * DRIFT || ema * DRIFT < runBase);
                if (drift || ran > recheck) {  // sahne değişti ya da süre doldu: ek karesiz kısa ölçüm, sonra yeni deneme
                    recheck = drift ? RECHECK_NS : Math.min(recheck * 2, RECHECK_MAX_NS);
                    enter(OFF, now);
                    return 0;
                }
            }
        }
        ema += (d - ema) * ALPHA;
        credit = Math.min(level, credit + Math.max(0, ema / period * FILL - 1));
        int out = (int) credit;
        credit -= out;
        return out;
    }

    private void enter(int s, long now) {
        state = s;
        stateAt = now;
        frames = 0;
        sum = credit = 0;
    }
}
