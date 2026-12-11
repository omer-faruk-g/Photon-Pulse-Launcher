package com.hybridengine.hud;

/**
 * v3.3 CPS: sol ve sağ tık için son basışların zaman damgaları (sabit boyutlu halka, tahsis yok). GLFW fare olayları
 * render thread'inde gelir; sayım HUD'da 5 Hz'de yapılır.
 */
public final class CpsCounter {
    private CpsCounter() {}

    private static final int N = 64;  // 1 sn'de 64'ten fazla tık sayılmaz
    private static final long WINDOW_NS = 1_000_000_000L;
    private static final long[] left = new long[N], right = new long[N];
    private static int li, ri;
    static volatile boolean hooked;  // SelfTestHud: mixin gerçekten çağrıldı

    public static void onPress(int button, int action) {
        hooked = true;
        if (action != 1) return;  // GLFW_PRESS
        long t = System.nanoTime();
        if (button == 0) left[li++ & (N - 1)] = t;
        else if (button == 1) right[ri++ & (N - 1)] = t;
    }

    public static int left() {
        return count(left);
    }

    public static int right() {
        return count(right);
    }

    private static int count(long[] ring) {
        long now = System.nanoTime();
        int c = 0;
        for (long t : ring)
            if (t != 0 && now - t < WINDOW_NS) c++;
        return c;
    }
}
