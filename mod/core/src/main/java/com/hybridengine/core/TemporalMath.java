package com.hybridengine.core;

/** 7.5 temporal upscale yardımcıları (Minecraft'tan bağımsız, birim testli). */
public final class TemporalMath {
    private TemporalMath() {}

    /** Halton dizisi (index >= 1, taban 2 ya da 3): [0, 1) aralığında düşük tutarsızlıklı alt piksel konumu. */
    public static double halton(int index, int base) {
        double f = 1, r = 0;
        int i = index;
        while (i > 0) {
            f /= base;
            r += f * (i % base);
            i /= base;
        }
        return r;
    }
}
