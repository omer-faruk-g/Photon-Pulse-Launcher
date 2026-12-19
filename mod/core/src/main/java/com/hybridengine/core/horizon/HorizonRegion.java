package com.hybridengine.core.horizon;

import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Arrays;
import java.util.zip.DeflaterOutputStream;
import java.util.zip.InflaterInputStream;

/**
 * Uzak Ufuk bölgesi: 32x32 chunk = 128x128 hücre, hücre 4x4 blok. Her hücrede en üst katı/su/yaprak bloğunun
 * yüksekliği ve harita rengi (0xRRGGBB). Tüm erişim nesne kilidiyle (örnekleyici render thread'inde yazar, ağ
 * üretici iş parçacığı okur). Dosya: "PPLH" + sürüm + deflate(yükseklikler, renkler).
 */
public final class HorizonRegion {
    public static final int CELLS = 128;            // bölge kenarı, hücre
    public static final int CELL_BLOCKS = 4;        // hücre kenarı, blok
    public static final int CELLS_PER_CHUNK = 4;
    public static final short NONE = Short.MIN_VALUE;
    private static final int MAGIC = 0x50504C48, VERSION = 1;

    private final short[] height = new short[CELLS * CELLS];
    private final int[] color = new int[CELLS * CELLS];
    private boolean dirty;
    private int filled;

    public HorizonRegion() {
        Arrays.fill(height, NONE);
    }

    private static int idx(int lx, int lz) {
        return (lz << 7) | lx;
    }

    /** lx/lz: bölge içi hücre (0..127). true: değer değişti. */
    public synchronized boolean set(int lx, int lz, int h, int rgb) {
        int i = idx(lx, lz);
        short hs = (short) h;
        rgb &= 0xFFFFFF;
        if (height[i] == hs && color[i] == rgb) return false;
        if (height[i] == NONE) filled++;
        height[i] = hs;
        color[i] = rgb;
        dirty = true;
        return true;
    }

    public synchronized short height(int lx, int lz) {
        return height[idx(lx, lz)];
    }

    public synchronized int color(int lx, int lz) {
        return color[idx(lx, lz)];
    }

    /** Okuyucu (ağ üretici) için tek kilitle bir dikdörtgeni kopyalar. Dışarıda kalan hücreler değişmez. */
    public synchronized void copy(int lx0, int lz0, int w, int d, short[] hOut, int[] cOut, int outW, int ox, int oz) {
        for (int z = 0; z < d; z++) {
            int src = idx(lx0, lz0 + z), dst = (oz + z) * outW + ox;
            System.arraycopy(height, src, hOut, dst, w);
            System.arraycopy(color, src, cOut, dst, w);
        }
    }

    public synchronized int filled() {
        return filled;
    }

    public synchronized boolean dirty() {
        return dirty;
    }

    /** Diske yazılamadı: değişiklikler kaybolmasın diye yeniden kirli işaretlenir. */
    public synchronized void markDirty() {
        dirty = true;
    }

    /** Dosyadan okunanı yalnızca boş hücrelere yazar (bu oturumda örneklenen daha yenidir). */
    public synchronized void mergeOlder(HorizonRegion old) {
        short[] oh;
        int[] oc;
        synchronized (old) {
            oh = old.height.clone();
            oc = old.color.clone();
        }
        for (int i = 0; i < height.length; i++) {
            if (height[i] == NONE && oh[i] != NONE) {
                height[i] = oh[i];
                color[i] = oc[i];
                filled++;
            }
        }
    }

    public void write(OutputStream out) throws IOException {
        byte[] raw;
        synchronized (this) {
            ByteArrayOutputStream b = new ByteArrayOutputStream(CELLS * CELLS * 6);
            DataOutputStream d = new DataOutputStream(b);
            for (short h : height) d.writeShort(h);
            for (int c : color) d.writeInt(c);
            d.flush();
            raw = b.toByteArray();
            dirty = false;
        }
        DataOutputStream o = new DataOutputStream(out);
        o.writeInt(MAGIC);
        o.writeInt(VERSION);
        try (DeflaterOutputStream z = new DeflaterOutputStream(o)) {
            z.write(raw);
        }
    }

    public static HorizonRegion read(InputStream in) throws IOException {
        DataInputStream d = new DataInputStream(in);
        if (d.readInt() != MAGIC || d.readInt() != VERSION) throw new IOException("Uzak Ufuk: bilinmeyen dosya");
        HorizonRegion r = new HorizonRegion();
        DataInputStream z = new DataInputStream(new InflaterInputStream(d));
        for (int i = 0; i < r.height.length; i++) {
            r.height[i] = z.readShort();
            if (r.height[i] != NONE) r.filled++;
        }
        for (int i = 0; i < r.color.length; i++) r.color[i] = z.readInt() & 0xFFFFFF;
        return r;
    }
}
