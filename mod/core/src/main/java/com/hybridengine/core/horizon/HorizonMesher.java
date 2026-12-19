package com.hybridengine.core.horizon;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * Uzak Ufuk karo ağı: hücre gruplarından (adım 1/2/4 hücre = 4/8/16 blok) Minecraft tarzı basamaklı bir yükseklik
 * ağı. Her grup bir üst yüz; komşu daha alçaksa (ya da verisi yoksa, 16 bloklık etek) yan yüz. Köşe 16 bayt:
 * float x, y, z (karo kökenine göre blok) + RGBA8 (yön gölgesi işlenmiş). Dörtgen sırası 0-1-2-2-3-0.
 * Minecraft'tan bağımsız, CoreTest sınar.
 */
public final class HorizonMesher {
    public static final int VERTEX_BYTES = 16;
    public static final int TILE = HorizonStore.TILE_CELLS;
    /** Karo başına en çok dörtgen: her grup 1 üst + 4 yan. */
    public static final int MAX_QUADS = TILE * TILE * 5;
    private static final int SKIRT = 16;
    // Minecraft'ın yön gölgeleri: üst 1.0, kuzey/güney 0.8, doğu/batı 0.6
    private static final float SHADE_NS = 0.8f, SHADE_EW = 0.6f;

    private final short[] h;
    private final int[] c;
    private final short[] gh;
    private final int[] gc;

    public HorizonMesher() {
        int n = (TILE + 8) * (TILE + 8);
        h = new short[n];
        c = new int[n];
        gh = new short[(TILE + 2) * (TILE + 2)];
        gc = new int[(TILE + 2) * (TILE + 2)];
    }

    /** Sonuç: dörtgen sayısı ve dikey sınırlar (görüş konisi elemesi için). quads == 0: karo boş. */
    public record Mesh(int quads, int minY, int maxY) {}

    public static ByteBuffer allocate() {
        return ByteBuffer.allocateDirect(MAX_QUADS * 4 * VERTEX_BYTES).order(ByteOrder.nativeOrder());
    }

    /**
     * @param step hücre adımı: 1, 2 ya da 4 (16'yı bölmeli)
     * @param out  {@link #allocate()} ile ayrılmış; position 0'dan yazılır, limit = kullanılan bayt
     */
    public Mesh build(HorizonStore store, int tx, int tz, int step, ByteBuffer out) {
        if (step != 1 && step != 2 && step != 4) throw new IllegalArgumentException("step " + step);
        int g = TILE / step;            // karo kenarı, grup
        int gw = g + 2;                 // bir grup kenar payı
        int cw = gw * step;             // kopyalanan hücre kenarı
        int cx0 = tx * TILE - step, cz0 = tz * TILE - step;
        store.snapshot(cx0, cz0, cw, cw, h, c);
        // grupla: yükseklik = en yüksek hücre, renk = mevcut hücrelerin ortalaması
        for (int gz = 0; gz < gw; gz++) {
            for (int gx = 0; gx < gw; gx++) {
                int max = Integer.MIN_VALUE, n = 0, r = 0, gg = 0, b = 0;
                for (int z = 0; z < step; z++) {
                    int row = (gz * step + z) * cw + gx * step;
                    for (int x = 0; x < step; x++) {
                        short hv = h[row + x];
                        if (hv == HorizonRegion.NONE) continue;
                        if (hv > max) max = hv;
                        int col = c[row + x];
                        r += (col >> 16) & 255;
                        gg += (col >> 8) & 255;
                        b += col & 255;
                        n++;
                    }
                }
                int i = gz * gw + gx;
                gh[i] = n == 0 ? HorizonRegion.NONE : (short) max;
                gc[i] = n == 0 ? 0 : ((r / n) << 16) | ((gg / n) << 8) | (b / n);
            }
        }
        out.clear();
        int quads = 0, minY = Integer.MAX_VALUE, maxY = Integer.MIN_VALUE;
        float s = step * HorizonRegion.CELL_BLOCKS;
        for (int gz = 1; gz <= g; gz++) {
            for (int gx = 1; gx <= g; gx++) {
                int i = gz * gw + gx;
                short hv = gh[i];
                if (hv == HorizonRegion.NONE) continue;
                int col = gc[i];
                float x0 = (gx - 1) * s, z0 = (gz - 1) * s, x1 = x0 + s, z1 = z0 + s;
                int top = hv + 1;
                quad(out, x0, top, z0, x0, top, z1, x1, top, z1, x1, top, z0, col, 1f);
                quads++;
                int low = top;
                // kuzey (-z), güney (+z), batı (-x), doğu (+x)
                int[] nb = {i - gw, i + gw, i - 1, i + 1};
                for (int d = 0; d < 4; d++) {
                    short nh = gh[nb[d]];
                    int bottom = nh == HorizonRegion.NONE ? hv + 1 - SKIRT : nh + 1;
                    if (bottom >= top) continue;
                    low = Math.min(low, bottom);
                    switch (d) {
                        case 0 -> quad(out, x0, top, z0, x1, top, z0, x1, bottom, z0, x0, bottom, z0, col, SHADE_NS);
                        case 1 -> quad(out, x1, top, z1, x0, top, z1, x0, bottom, z1, x1, bottom, z1, col, SHADE_NS);
                        case 2 -> quad(out, x0, top, z1, x0, top, z0, x0, bottom, z0, x0, bottom, z1, col, SHADE_EW);
                        default -> quad(out, x1, top, z0, x1, top, z1, x1, bottom, z1, x1, bottom, z0, col, SHADE_EW);
                    }
                    quads++;
                }
                minY = Math.min(minY, low);
                maxY = Math.max(maxY, top);
            }
        }
        out.flip();
        return quads == 0 ? new Mesh(0, 0, 0) : new Mesh(quads, minY, maxY);
    }

    private static void quad(ByteBuffer o, float ax, float ay, float az, float bx, float by, float bz, float cx, float cy,
                             float cz, float dx, float dy, float dz, int rgb, float shade) {
        int r = (int) (((rgb >> 16) & 255) * shade), g = (int) (((rgb >> 8) & 255) * shade), b = (int) ((rgb & 255) * shade);
        int packed = (r & 255) | (g & 255) << 8 | (b & 255) << 16 | 0xFF000000;
        boolean little = o.order() == ByteOrder.LITTLE_ENDIAN;
        if (!little) packed = Integer.reverseBytes(packed);
        o.putFloat(ax).putFloat(ay).putFloat(az).putInt(packed);
        o.putFloat(bx).putFloat(by).putFloat(bz).putInt(packed);
        o.putFloat(cx).putFloat(cy).putFloat(cz).putInt(packed);
        o.putFloat(dx).putFloat(dy).putFloat(dz).putInt(packed);
    }

    /** Uzaklığa göre adım: yakın karolar 4 blok, orta 8, uzak 16 blok çözünürlük. d: kameradan karo merkezine (blok). */
    public static int stepFor(double d) {
        return d < 256 ? 1 : d < 640 ? 2 : 4;
    }
}
