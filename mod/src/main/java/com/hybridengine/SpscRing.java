package com.hybridengine;

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * Java tarafı ÜRETİCİ: tek thread (render thread) kayıt yazar, C++ ({@code NativeBridge.ringDrain}) tüketir.
 * Yerleşim native/src/ring.h ile birebir aynıdır: head@0, tail@64 (ayrı cache line), kayıtlar@128 x 16 bayt.
 * {@link #push} tahsis yapmaz (Zero-GC): yalnızca direct buffer'a mutlak indeksli yazma + VarHandle release.
 */
public final class SpscRing {
    public static final int HEAD = 0;
    public static final int TAIL = 64;
    public static final int DATA = 128;
    public static final int RECORD = 16;

    // Direct buffer üzerinde int görünümü; getAcquire/setRelease için ofset 4'e hizalı olmalı (0 ve 64 öyle).
    private static final VarHandle INT =
            MethodHandles.byteBufferViewVarHandle(int[].class, ByteOrder.nativeOrder());

    private final ByteBuffer buf;
    private final int mask;
    private int head;        // head'in tek yazarı biziz; buffer'dan geri okumaya gerek yok
    private int cachedTail;  // tüketicinin son görülen tail'i; yalnızca halka dolu görünürse yenilenir

    /** {@code capacity} 2'nin kuvveti olmalı. Sadece başlangıçta çağır (buffer tahsis eder). */
    public SpscRing(int capacity) {
        if (capacity < 2 || Integer.bitCount(capacity) != 1) throw new IllegalArgumentException("2'nin kuvveti olmali");
        this.buf = NativeBridge.allocateAligned(bytes(capacity));
        this.mask = capacity - 1;
    }

    public static int bytes(int capacity) {
        return DATA + capacity * RECORD;
    }

    public ByteBuffer buffer() {
        return buf;
    }

    /** Halka doluysa false döner (kayıt düşer; render thread'i asla beklemez). */
    public boolean push(int type, int a, double value) {
        final int h = head;
        if (h - cachedTail == mask + 1) {
            cachedTail = (int) INT.getAcquire(buf, TAIL);
            if (h - cachedTail == mask + 1) return false;
        }
        final int off = DATA + (h & mask) * RECORD;
        buf.putInt(off, type);
        buf.putInt(off + 4, a);
        buf.putDouble(off + 8, value);
        INT.setRelease(buf, HEAD, h + 1);  // önce kayıt, sonra yayın: tüketici acquire ile görür
        head = h + 1;
        return true;
    }
}
