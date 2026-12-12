package com.hybridengine.core;

import java.util.Arrays;

/**
 * Kare süreleri halkası (son 4096 kare). Her karede yalnızca bir System.nanoTime ve bir dizi yazımı; tahsis yok.
 * Yalnızca benchmark kartı tuşu ya da Mod FPS Analizi açıkken beslenir (Features).
 */
public final class FrameClock {
    static final int N = 4096;
    private final long[] ns = new long[N];
    private int count, head;
    private long last;

    /** Render thread'inde her kare. */
    public void frame() {
        long now = System.nanoTime();
        if (last != 0) {
            long d = now - last;
            if (d > 0 && d < 2_000_000_000L) {  // 2 s'den uzun duraklama (menü, yükleme) sayılmaz
                ns[head] = d;
                head = (head + 1) & (N - 1);
                if (count < N) count++;
            }
        }
        last = now;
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
