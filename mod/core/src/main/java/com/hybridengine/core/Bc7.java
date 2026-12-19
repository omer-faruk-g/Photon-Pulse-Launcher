package com.hybridengine.core;

/**
 * 7.5 doku sıkıştırma: BC7 (BPTC) mod 6 kodlayıcı + çözücü (Minecraft'tan bağımsız, birim testli).
 * <p>
 * Mod 6: 4x4 blok başına 16 bayt (RGBA8'in 4'te 1'i), tek bölüm, RGBA uç noktaları 7 bit + blok başına 2 p-biti,
 * 16 seviyeli (4 bit) indeks. Büyük doku paketlerinin (64x ve üstü) yumuşak geçişli dokularında kayıp gözle seçilmez;
 * 16x piksel sanatında 4x4 blokta 2'den fazla, tek doğru üzerinde olmayan renk olabileceği için oyun tarafı yalnızca
 * büyük atlaslarda kullanır.
 * <p>
 * Kodlama: ortalama + temel eksen (kovaryans, kuvvet yinelemesi) -> pikseller eksene izdüşürülür -> uç noktalar en
 * küçük / en büyük izdüşüm; 4 p-biti birleşimi denenir; bir en küçük kareler iyileştirmesi. Tamamen saydam/opak
 * bloklarda alfa tam korunur (255 ve 0 değerleri 7 bit + p-biti ile tam ifade edilir). Kare yolunda tahsis yok (çağıran Scratch verir; yalnızca çapa takası küçük bir dizi ayırır).
 * <p>
 * Bit düzeni (LSB önce): mod (7 bit: 0000001), R0 R1 G0 G1 B0 B1 A0 A1 (7'şer), P0, P1, indeksler (piksel 0: 3 bit,
 * diğerleri 4 bit). Piksel 0'ın indeksinin üst biti 0 olmalı: değilse uç noktalar yer değiştirir ve indeksler ters çevrilir.
 */
public final class Bc7 {
    private Bc7() {}

    private static final int[] W4 = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
    /** Alfa hatası ağırlığı: kesik (cutout) kenarlar ve saydam pikseller için 0/255 alfa önce korunur. */
    private static final int ALPHA_W = 8;

    /** Tek iş parçacığına ait geçici tamponlar (kodlayıcı iş parçacığı başına bir tane). */
    public static final class Scratch {
        final float[] px = new float[64];
        final int[] e = new int[8];       // 7 bit uç noktalar: r0 g0 b0 a0 r1 g1 b1 a1
        final int[] bestE = new int[8];
        final int[] idx = new int[16];
        final int[] bestIdx = new int[16];
        final int[] pal = new int[64];
    }

    /**
     * 16 piksel (satır sırası, her biri 0xAABBGGRR, NativeImage ile aynı) -> 16 bayt; out[off..off+15].
     * Dönüş: karesel hata toplamı (test / kalite için).
     */
    public static long encode(int[] rgba, byte[] out, int off, Scratch s) {
        float[] px = s.px;
        float mr = 0, mg = 0, mb = 0, ma = 0;
        boolean same = true;
        for (int i = 0; i < 16; i++) {
            int c = rgba[i];
            if (c != rgba[0]) same = false;
            float r = c & 0xFF, g = (c >>> 8) & 0xFF, b = (c >>> 16) & 0xFF, a = c >>> 24;
            px[i * 4] = r;
            px[i * 4 + 1] = g;
            px[i * 4 + 2] = b;
            px[i * 4 + 3] = a;
            mr += r;
            mg += g;
            mb += b;
            ma += a;
        }
        mr /= 16f;
        mg /= 16f;
        mb /= 16f;
        ma /= 16f;

        float lo0, lo1, lo2, lo3, hi0, hi1, hi2, hi3;
        if (same) {
            lo0 = hi0 = px[0];
            lo1 = hi1 = px[1];
            lo2 = hi2 = px[2];
            lo3 = hi3 = px[3];
        } else {
            // Kovaryans (simetrik 4x4) + kuvvet yinelemesi.
            float c00 = 0, c01 = 0, c02 = 0, c03 = 0, c11 = 0, c12 = 0, c13 = 0, c22 = 0, c23 = 0, c33 = 0;
            for (int i = 0; i < 16; i++) {
                float r = px[i * 4] - mr, g = px[i * 4 + 1] - mg, b = px[i * 4 + 2] - mb, a = px[i * 4 + 3] - ma;
                c00 += r * r; c01 += r * g; c02 += r * b; c03 += r * a;
                c11 += g * g; c12 += g * b; c13 += g * a;
                c22 += b * b; c23 += b * a;
                c33 += a * a;
            }
            float vr = 1f, vg = 0.7f, vb = 0.5f, va = 0.3f;
            // Başlangıç ekseni: en uzak iki pikselin farkı yön için daha güvenli (simetrik dağılımlarda).
            float maxd = -1;
            for (int i = 0; i < 16; i++) {
                float r = px[i * 4] - mr, g = px[i * 4 + 1] - mg, b = px[i * 4 + 2] - mb, a = px[i * 4 + 3] - ma;
                float d = r * r + g * g + b * b + a * a;
                if (d > maxd) {
                    maxd = d;
                    vr = r; vg = g; vb = b; va = a;
                }
            }
            for (int it = 0; it < 6; it++) {
                float nr = c00 * vr + c01 * vg + c02 * vb + c03 * va;
                float ng = c01 * vr + c11 * vg + c12 * vb + c13 * va;
                float nb = c02 * vr + c12 * vg + c22 * vb + c23 * va;
                float na = c03 * vr + c13 * vg + c23 * vb + c33 * va;
                float len = (float) Math.sqrt(nr * nr + ng * ng + nb * nb + na * na);
                if (len < 1e-6f) break;
                vr = nr / len; vg = ng / len; vb = nb / len; va = na / len;
            }
            float len = (float) Math.sqrt(vr * vr + vg * vg + vb * vb + va * va);
            if (len < 1e-6f) {
                vr = vg = vb = 0.5f;
                va = 0.5f;
            } else {
                vr /= len; vg /= len; vb /= len; va /= len;
            }
            float tmin = Float.MAX_VALUE, tmax = -Float.MAX_VALUE;
            for (int i = 0; i < 16; i++) {
                float t = (px[i * 4] - mr) * vr + (px[i * 4 + 1] - mg) * vg + (px[i * 4 + 2] - mb) * vb + (px[i * 4 + 3] - ma) * va;
                if (t < tmin) tmin = t;
                if (t > tmax) tmax = t;
            }
            lo0 = mr + vr * tmin; lo1 = mg + vg * tmin; lo2 = mb + vb * tmin; lo3 = ma + va * tmin;
            hi0 = mr + vr * tmax; hi1 = mg + vg * tmax; hi2 = mb + vb * tmax; hi3 = ma + va * tmax;
        }

        if (same && flat(rgba[0], s)) {
            write(s.bestE, s.bestIdx, s.e[0], s.e[1], out, off);
            return 0;
        }
        long best = Long.MAX_VALUE;
        int bestP = 0;
        for (int pass = 0; pass < 2; pass++) {
            for (int p = 0; p < 4; p++) {
                int p0 = p & 1, p1 = p >> 1;
                s.e[0] = q7(lo0, p0); s.e[1] = q7(lo1, p0); s.e[2] = q7(lo2, p0); s.e[3] = q7(lo3, p0);
                s.e[4] = q7(hi0, p1); s.e[5] = q7(hi1, p1); s.e[6] = q7(hi2, p1); s.e[7] = q7(hi3, p1);
                long err = assign(s, p0, p1);
                if (err < best) {
                    best = err;
                    bestP = p;
                    System.arraycopy(s.e, 0, s.bestE, 0, 8);
                    System.arraycopy(s.idx, 0, s.bestIdx, 0, 16);
                }
                if (err == 0) break;
            }
            if (pass == 1 || best == 0 || same) break;
            // En küçük kareler: indeks ağırlıklarına göre uç noktaları yeniden çöz (tek iyileştirme).
            float aa = 0, ab = 0, bb = 0;
            float x0 = 0, x1 = 0, x2 = 0, x3 = 0, y0 = 0, y1 = 0, y2 = 0, y3 = 0;
            for (int i = 0; i < 16; i++) {
                float w = W4[s.bestIdx[i]] / 64f, u = 1f - w;
                aa += u * u; ab += u * w; bb += w * w;
                float r = px[i * 4], g = px[i * 4 + 1], b = px[i * 4 + 2], a = px[i * 4 + 3];
                x0 += u * r; x1 += u * g; x2 += u * b; x3 += u * a;
                y0 += w * r; y1 += w * g; y2 += w * b; y3 += w * a;
            }
            float det = aa * bb - ab * ab;
            if (Math.abs(det) < 1e-6f) break;
            float id = 1f / det;
            lo0 = (bb * x0 - ab * y0) * id; hi0 = (aa * y0 - ab * x0) * id;
            lo1 = (bb * x1 - ab * y1) * id; hi1 = (aa * y1 - ab * x1) * id;
            lo2 = (bb * x2 - ab * y2) * id; hi2 = (aa * y2 - ab * x2) * id;
            lo3 = (bb * x3 - ab * y3) * id; hi3 = (aa * y3 - ab * x3) * id;
        }
        write(s.bestE, s.bestIdx, bestP & 1, bestP >> 1, out, off);
        return best;
    }

    /**
     * Düz renkli blok: her kanal için (uç0, uç1, indeks) birebir veren birleşim aranır (p-biti kanallar arasında ortak
     * olduğundan karışık tek/çift kanallar ancak ara indeksle birebir olur). Bulunursa s.bestE/bestIdx dolar,
     * p-bitleri s.e[0], s.e[1]'e yazılır.
     */
    private static boolean flat(int c, Scratch s) {
        int[] ch = {c & 0xFF, (c >>> 8) & 0xFF, (c >>> 16) & 0xFF, c >>> 24};
        for (int p = 0; p < 4; p++) {
            int p0 = p & 1, p1 = p >> 1;
            for (int k = 0; k < 16; k++) {
                int w = W4[k], u = 64 - w;
                boolean all = true;
                for (int i = 0; i < 4 && all; i++) {
                    boolean found = false;
                    int base = ch[i] >> 1;
                    for (int a = Math.max(0, base - 2); a <= Math.min(127, base + 2) && !found; a++) {
                        for (int b = Math.max(0, base - 2); b <= Math.min(127, base + 2); b++) {
                            int v = (u * (a << 1 | p0) + w * (b << 1 | p1) + 32) >> 6;
                            if (v == ch[i]) {
                                s.bestE[i] = a;
                                s.bestE[4 + i] = b;
                                found = true;
                                break;
                            }
                        }
                    }
                    all = found;
                }
                if (all) {
                    java.util.Arrays.fill(s.bestIdx, k);
                    s.e[0] = p0;
                    s.e[1] = p1;
                    return true;
                }
            }
        }
        return false;
    }

    private static int q7(float v, int p) {
        // (q << 1 | p) en yakın 8 bit değere.
        int q = Math.round((v - p) / 2f);
        return q < 0 ? 0 : Math.min(q, 127);
    }

    private static long assign(Scratch s, int p0, int p1) {
        int[] e = s.e;
        int[] pal = s.pal;
        int r0 = e[0] << 1 | p0, g0 = e[1] << 1 | p0, b0 = e[2] << 1 | p0, a0 = e[3] << 1 | p0;
        int r1 = e[4] << 1 | p1, g1 = e[5] << 1 | p1, b1 = e[6] << 1 | p1, a1 = e[7] << 1 | p1;
        for (int k = 0; k < 16; k++) {
            int w = W4[k], u = 64 - w;
            pal[k * 4] = (u * r0 + w * r1 + 32) >> 6;
            pal[k * 4 + 1] = (u * g0 + w * g1 + 32) >> 6;
            pal[k * 4 + 2] = (u * b0 + w * b1 + 32) >> 6;
            pal[k * 4 + 3] = (u * a0 + w * a1 + 32) >> 6;
        }
        float[] px = s.px;
        long total = 0;
        for (int i = 0; i < 16; i++) {
            int r = (int) px[i * 4], g = (int) px[i * 4 + 1], b = (int) px[i * 4 + 2], a = (int) px[i * 4 + 3];
            int bi = 0, be = Integer.MAX_VALUE;
            for (int k = 0; k < 16; k++) {
                int dr = r - pal[k * 4], dg = g - pal[k * 4 + 1], db = b - pal[k * 4 + 2], da = a - pal[k * 4 + 3];
                int d = dr * dr + dg * dg + db * db + da * da * ALPHA_W;
                if (d < be) {
                    be = d;
                    bi = k;
                }
            }
            s.idx[i] = bi;
            total += be;
        }
        return total;
    }

    private static void write(int[] e, int[] idx, int p0, int p1, byte[] out, int off) {
        int[] ee = e;
        int[] ii = idx;
        if (ii[0] >= 8) {  // çapa pikselinin üst biti 0 olmalı
            ee = new int[]{e[4], e[5], e[6], e[7], e[0], e[1], e[2], e[3]};
            ii = new int[16];
            for (int i = 0; i < 16; i++) ii[i] = 15 - idx[i];
            int t = p0;
            p0 = p1;
            p1 = t;
        }
        long lo = 1L << 6;  // mod 6
        int bit = 7;
        // R0 R1 G0 G1 B0 B1 A0 A1
        int[] order = {ee[0], ee[4], ee[1], ee[5], ee[2], ee[6], ee[3], ee[7]};
        long hi = 0;
        for (int v : order) {
            for (int b = 0; b < 7; b++, bit++) {
                if (((v >> b) & 1) != 0) {
                    if (bit < 64) lo |= 1L << bit;
                    else hi |= 1L << (bit - 64);
                }
            }
        }
        // bit 63: P0, bit 64: P1
        if (p0 != 0) lo |= 1L << 63;
        if (p1 != 0) hi |= 1L;
        bit = 65;
        for (int i = 0; i < 16; i++) {
            int n = i == 0 ? 3 : 4;
            for (int b = 0; b < n; b++, bit++) {
                if (((ii[i] >> b) & 1) != 0) hi |= 1L << (bit - 64);
            }
        }
        for (int i = 0; i < 8; i++) {
            out[off + i] = (byte) (lo >>> (8 * i));
            out[off + 8 + i] = (byte) (hi >>> (8 * i));
        }
    }

    /** Mod 6 bloğu çözer (test ve kısmi blok güncellemesi için). Diğer modlar desteklenmez: false. */
    public static boolean decode(byte[] in, int off, int[] rgba) {
        long lo = 0, hi = 0;
        for (int i = 0; i < 8; i++) {
            lo |= (in[off + i] & 0xFFL) << (8 * i);
            hi |= (in[off + 8 + i] & 0xFFL) << (8 * i);
        }
        if ((lo & 0x7F) != (1 << 6)) return false;
        int[] v = new int[8];
        int bit = 7;
        for (int k = 0; k < 8; k++) {
            int x = 0;
            for (int b = 0; b < 7; b++, bit++) {
                long src = bit < 64 ? (lo >>> bit) : (hi >>> (bit - 64));
                x |= (int) (src & 1) << b;
            }
            v[k] = x;
        }
        int p0 = (int) (lo >>> 63) & 1, p1 = (int) (hi & 1);
        int r0 = v[0] << 1 | p0, r1 = v[1] << 1 | p1, g0 = v[2] << 1 | p0, g1 = v[3] << 1 | p1;
        int b0 = v[4] << 1 | p0, b1 = v[5] << 1 | p1, a0 = v[6] << 1 | p0, a1 = v[7] << 1 | p1;
        bit = 65;
        for (int i = 0; i < 16; i++) {
            int n = i == 0 ? 3 : 4, x = 0;
            for (int b = 0; b < n; b++, bit++) x |= (int) ((hi >>> (bit - 64)) & 1) << b;
            int w = W4[x], u = 64 - w;
            int r = (u * r0 + w * r1 + 32) >> 6, g = (u * g0 + w * g1 + 32) >> 6;
            int b = (u * b0 + w * b1 + 32) >> 6, a = (u * a0 + w * a1 + 32) >> 6;
            rgba[i] = r | g << 8 | b << 16 | a << 24;
        }
        return true;
    }

    /** Bir seviyenin bayt boyutu (blok hizalı yukarı yuvarlanır). */
    public static long levelBytes(int w, int h) {
        return (long) ((w + 3) >> 2) * ((h + 3) >> 2) * 16L;
    }
}
