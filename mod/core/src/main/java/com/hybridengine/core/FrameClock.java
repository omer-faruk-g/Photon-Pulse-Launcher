package com.hybridengine.core;

import java.util.Arrays;

/**
 * Kare süreleri halkası (son 4096 kare). Her karede yalnızca bir System.nanoTime ve bir dizi yazımı; tahsis yok.
 * Yalnızca benchmark kartı tuşu ya da Mod FPS Analizi açıkken beslenir (Features).
 * v5.1: saniye başına özet (o saniyenin ortalama ve en kötü kare süresi) son 30 dakika için ayrı bir halkada tutulur.
 * Kare başına ek iş bir toplama ve bir karşılaştırmadır; saniyede bir kez iki float yazılır. Launcher bu seriyi oyun
 * kapanınca analysis/last.json'daki "frametimes" alanından okuyup kare süresi grafiği çizer.
 */
public final class FrameClock {
    static final int N = 4096;
    static final int SERIES = 1800;  // 30 dakika, saniyede bir nokta
    private final long[] ns = new long[N];
    private int count, head;
    private long last;
    private final float[] secAvg = new float[SERIES], secMax = new float[SERIES];
    private int secCount, secHead, secFrames;
    private long secSum, secWorst;
    private final Object seriesLock = new Object();

    /** Render thread'inde her kare. */
    public void frame() {
        long now = System.nanoTime();
        if (last != 0) {
            long d = now - last;
            if (d > 0 && d < 2_000_000_000L) {  // 2 s'den uzun duraklama (menü, yükleme) sayılmaz
                ns[head] = d;
                head = (head + 1) & (N - 1);
                if (count < N) count++;
                secSum += d;
                secFrames++;
                if (d > secWorst) secWorst = d;
                if (secSum >= 1_000_000_000L) pushSecond();
            }
        }
        last = now;
    }

    private void pushSecond() {
        synchronized (seriesLock) {
            secAvg[secHead] = (float) (secSum / 1e6 / secFrames);
            secMax[secHead] = (float) (secWorst / 1e6);
            secHead = (secHead + 1) % SERIES;
            if (secCount < SERIES) secCount++;
        }
        secSum = 0;
        secFrames = 0;
        secWorst = 0;
    }

    /** Saniye başına {ortalama ms, en kötü ms}, eskiden yeniye (en çok 1800 nokta). Başka thread'den okunabilir. */
    public float[][] series() {
        synchronized (seriesLock) {
            float[][] out = new float[secCount][2];
            int start = (secHead - secCount + SERIES) % SERIES;
            for (int i = 0; i < secCount; i++) {
                int k = (start + i) % SERIES;
                out[i][0] = secAvg[k];
                out[i][1] = secMax[k];
            }
            return out;
        }
    }

    public record Stats(double avgFps, double peakFps, double low1Fps, double frameMs, double seconds, int frames) {}

    /** Son `seconds` saniyedeki kareler (en fazla halka boyu). Kare yoksa null. */
    public Stats stats(double seconds) {
        int n = 0;
        long total = 0;
        long limit = (long) (seconds * 1e9);
        long[] tmp = new long[count];
        for (int i = 0; i < count && total < limit; i++) {
            long d = ns[(head - 1 - i) & (N - 1)];
            tmp[n++] = d;
            total += d;
        }
        if (n == 0) return null;
        long[] sorted = Arrays.copyOf(tmp, n);
        Arrays.sort(sorted);
        double avgMs = total / 1e6 / n;
        // %1 düşük: en yavaş %1 karenin ortalama süresinden FPS (en az bir kare)
        int k = Math.max(1, n / 100);
        long slow = 0;
        for (int i = n - k; i < n; i++) slow += sorted[i];
        double low1 = 1e9 / (slow / (double) k);
        double peak = 1e9 / Math.max(1, sorted[Math.min(n - 1, n / 200)]);  // en hızlı %0.5 (tek ani kare değil)
        return new Stats(1000.0 / avgMs, peak, low1, avgMs, total / 1e9, n);
    }
}
