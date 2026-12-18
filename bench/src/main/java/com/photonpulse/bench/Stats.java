package com.photonpulse.bench;

import java.util.Arrays;

/** Kare süresi özetleri. lowXFps = 1000 / en yavaş %X karenin ortalama süresi (ms); oyun ölçümündeki yaygın tanım. */
public final class Stats {
    public final int frames;
    public final double seconds, avgFps, p50Ms, p99Ms, low1Fps, low01Fps;

    private Stats(int frames, double seconds, double avgFps, double p50Ms, double p99Ms, double low1Fps, double low01Fps) {
        this.frames = frames;
        this.seconds = seconds;
        this.avgFps = avgFps;
        this.p50Ms = p50Ms;
        this.p99Ms = p99Ms;
        this.low1Fps = low1Fps;
        this.low01Fps = low01Fps;
    }

    public static Stats of(double[] ms, int n) {
        if (n <= 0) return new Stats(0, 0, 0, 0, 0, 0, 0);
        double[] s = Arrays.copyOf(ms, n);
        Arrays.sort(s);
        double sum = 0;
        for (double v : s) sum += v;
        return new Stats(n, sum / 1000.0, sum > 0 ? n * 1000.0 / sum : 0, percentile(s, 0.50), percentile(s, 0.99),
                low(s, 0.01), low(s, 0.001));
    }

    /** Sıralı dizide en yakın sıra yüzdeliği. */
    static double percentile(double[] sorted, double q) {
        int i = (int) Math.ceil(q * sorted.length) - 1;
        return sorted[Math.max(0, Math.min(sorted.length - 1, i))];
    }

    static double low(double[] sorted, double frac) {
        int k = Math.max(1, (int) Math.round(sorted.length * frac));
        double sum = 0;
        for (int i = sorted.length - k; i < sorted.length; i++) sum += sorted[i];
        double mean = sum / k;
        return mean > 0 ? 1000.0 / mean : 0;
    }
}
