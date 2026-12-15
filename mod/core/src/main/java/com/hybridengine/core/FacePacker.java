package com.hybridengine.core;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;

/**
 * v7.1 hibrit Vulkan arazi hattı: Sodium'un ürettiği bir dörtgeni (4 köşe) tam küp yüzü olarak tanır ve 8/16 baytlık
 * pakete çevirir. Yerleşim native/src/vkt/pack.h ile bit bit aynıdır (altın değerler CoreTest'te ve pack_test'te).
 *
 * <p>Kabul koşulları (biri tutmazsa dörtgen olduğu gibi Sodium'a kalır, görüntü değişmez):
 * eksen hizalı birim kare, köşeler tam sayı ızgarada ve bölüm içinde; UV'ler sprite'ın tam köşeleri (8 yönden biri);
 * 4 köşe rengi aynı; AO köşe başına {1, .8, .6, .4, .2} x yön gölgesi; ışık 0-255.
 *
 * <p>İş parçacığı: her Sodium derleme iş parçacığı kendi {@link Section} nesnesini kullanır (tahsissiz; yalnızca bölüm
 * bitince sonuç dizileri kopyalanır).
 */
public final class FacePacker {
    private FacePacker() {}

    public static final int DOWN = 0, UP = 1, NORTH = 2, SOUTH = 3, WEST = 4, EAST = 5;
    public static final int MAX_SPRITES = 1 << 15, MAX_PALETTE = 256;
    // pack.h kDirAxes ile aynı (taban, U, V)
    static final int[][] BASE = {{0, 0, 0}, {0, 1, 0}, {0, 0, 0}, {0, 0, 1}, {0, 0, 0}, {1, 0, 0}};
    static final int[][] U = {{1, 0, 0}, {0, 0, 1}, {0, 1, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}};
    static final int[][] V = {{0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 1, 0}, {0, 0, 1}};
    static final float[] AO_LEVELS = {1.0F, 0.8F, 0.6F, 0.4F, 0.2F};
    private static final int[] CORNER_S = {0, 1, 1, 0}, CORNER_T = {0, 0, 1, 1};

    /** Sonuç kodları: &gt; 0 kabul, &lt;= 0 ret nedeni (F9 teşhisi için sayılır). */
    public static final int COMPACT = 1, WIDE = 2;
    public static final int R_SHAPE = 0, R_UV = -1, R_COLOR = -2, R_AO = -3, R_LIGHT = -4, R_PALETTE = -5, R_SPRITE = -6;
    public static final int REASONS = 7;

    // ---------------------------------------------------------------- kodlama (pack.h)

    private static long bits(long v, int at, int n) {
        return (v & ((1L << n) - 1L)) << at;
    }

    static long head(int x, int y, int z, int dir, int sprite, int orient, int material, int tint) {
        return bits(x, 0, 4) | bits(y, 4, 4) | bits(z, 8, 4) | bits(dir, 12, 3) | bits(sprite, 15, 15)
                | bits(orient, 30, 3) | bits(material, 33, 3) | bits(tint, 36, 8);
    }

    /** Kompakt paket: ışık seviyeleri (0-15) 4 köşede aynı. ao: 4 köşenin AO seviye indisi (0-4). */
    public static long encodeCompact(int x, int y, int z, int dir, int sprite, int orient, int material, int tint,
                                     int blockLevel, int skyLevel, int[] ao) {
        long w = head(x, y, z, dir, sprite, orient, material, tint) | bits(blockLevel, 44, 4) | bits(skyLevel, 48, 4);
        for (int k = 0; k < 4; k++) w |= bits(ao[k], 52 + 3 * k, 3);
        return w;
    }

    /** Geniş paket: köşe başına ham ışık (0-255). out[at], out[at+1]. */
    public static void encodeWide(int x, int y, int z, int dir, int sprite, int orient, int material, int tint,
                                  int[] block, int[] sky, int[] ao, long[] out, int at) {
        long w = head(x, y, z, dir, sprite, orient, material, tint);
        for (int k = 0; k < 4; k++) w |= bits(ao[k], 44 + 3 * k, 3);
        long l = 0;
        for (int k = 0; k < 4; k++) l |= bits(block[k], 16 * k, 8) | bits(sky[k], 16 * k + 8, 8);
        out[at] = w;
        out[at + 1] = l;
    }

    /** pack.h orient_uv: UV yönü o için köşe k'nın sprite içi (a,b); a*2+b döner. */
    public static int orientUv(int o, int k) {
        int s = CORNER_S[k], t = CORNER_T[k];
        if ((o & 4) != 0) s = 1 - s;
        for (int r = 0; r < (o & 3); r++) {
            int ns = t, nt = 1 - s;
            s = ns;
            t = nt;
        }
        return s * 2 + t;
    }

    private static final byte[] ORIENT_OF = new byte[256];  // (k0..k3 için a*2+b, 2 bit) -> yön+1, 0 = yok
    static {
        for (int o = 0; o < 8; o++) {
            int sig = 0;
            for (int k = 0; k < 4; k++) sig |= orientUv(o, k) << (2 * k);
            ORIENT_OF[sig] = (byte) (o + 1);
        }
    }

    // ---------------------------------------------------------------- bölüm toplayıcı

    /** Bir bölümün yakalanan yüzleri. Bir derleme iş parçacığına ait; {@link #reset} ile yeniden kullanılır. */
    public static final class Section {
        public final int[] palette = new int[MAX_PALETTE];
        public int paletteSize;
        public long[] compact = new long[1024];
        public int nCompact;
        public long[] wide = new long[512];  // çiftler
        public int nWide;
        public final int[] rejects = new int[REASONS];
        private final int[] palKeys = new int[512];
        private final short[] palVals = new short[512];
        // tryAdd geçicileri
        private final int[] ao = new int[4], block = new int[4], sky = new int[4];
        private final int[] cornerOfVertex = new int[4];

        public Section() {
            reset();
        }

        public void reset() {
            paletteSize = nCompact = nWide = 0;
            Arrays.fill(palVals, (short) -1);
            Arrays.fill(rejects, 0);
        }

        public int faces() {
            return nCompact + nWide;
        }

        int paletteIndex(int abgr) {
            int h = (abgr * 0x9E3779B1) >>> 23;  // 9 bit
            for (int i = 0; i < 512; i++) {
                int slot = (h + i) & 511;
                if (palVals[slot] < 0) {
                    if (paletteSize >= MAX_PALETTE) return -1;
                    palKeys[slot] = abgr;
                    palVals[slot] = (short) paletteSize;
                    palette[paletteSize] = abgr;
                    return paletteSize++;
                }
                if (palKeys[slot] == abgr) return palVals[slot];
            }
            return -1;
        }

        void pushCompact(long w) {
            if (nCompact == compact.length) compact = Arrays.copyOf(compact, compact.length * 2);
            compact[nCompact++] = w;
        }

        long[] wideSlot() {
            if (2 * nWide + 2 > wide.length) wide = Arrays.copyOf(wide, wide.length * 2);
            return wide;
        }
    }

    private static boolean near(float v, float target) {
        return Math.abs(v - target) < 1.0e-4F;
    }

    private static int roundInt(float v) {
        return Math.round(v);
    }

    /**
     * Dörtgeni dener. pos: 4 x (x,y,z) bölüm-yerel; color: ABGR; ao: Sodium parlaklığı (AO x yön gölgesi);
     * uv: 4 x (u,v); light: (gökyüzü &lt;&lt; 16) | blok; sprite sınırları u0 v0 u1 v1; shade: yön gölgeleri (Direction
     * sırası); material: Sodium MaterialParameters bitleri. Kabul edilirse pakete eklenir ve &gt; 0 döner.
     */
    public static int tryAdd(Section s, float[] pos, int[] color, float[] ao, float[] uv, int[] light,
                             float su0, float sv0, float su1, float sv1, int spriteId, int material, float[] shade) {
        int r = classify(s, pos, color, ao, uv, light, su0, sv0, su1, sv1, spriteId, material, shade);
        if (r <= 0) s.rejects[-r]++;
        return r;
    }

    private static int classify(Section s, float[] pos, int[] color, float[] ao, float[] uv, int[] light,
                                float su0, float sv0, float su1, float sv1, int spriteId, int material, float[] shade) {
        if (spriteId < 0 || spriteId >= MAX_SPRITES) return R_SPRITE;
        // Düzlem ekseni: 4 köşede aynı olan tek eksen.
        int axis = -1;
        for (int a = 0; a < 3; a++) {
            float v0 = pos[a];
            if (near(pos[3 + a], v0) && near(pos[6 + a], v0) && near(pos[9 + a], v0)) {
                if (axis >= 0) return R_SHAPE;
                axis = a;
            }
        }
        if (axis < 0) return R_SHAPE;
        // Sarım normali (köşegenlerin vektörel çarpımı) düzlem ekseni boyunca yönü verir.
        int a1 = (axis + 1) % 3, a2 = (axis + 2) % 3;
        float d0a = pos[6 + a1] - pos[a1], d0b = pos[6 + a2] - pos[a2];
        float d1a = pos[9 + a1] - pos[3 + a1], d1b = pos[9 + a2] - pos[3 + a2];
        float n = d0a * d1b - d0b * d1a;  // (a1, a2, axis) sağ elli: axis bileşeni
        if (Math.abs(n) < 0.5F) return R_SHAPE;
        boolean positive = n > 0;
        int dir = switch (axis) {
            case 0 -> positive ? EAST : WEST;
            case 1 -> positive ? UP : DOWN;
            default -> positive ? SOUTH : NORTH;
        };
        float plane = pos[axis];
        int p = roundInt(plane);
        if (!near(plane, p)) return R_SHAPE;
        int bx, by, bz;
        float minA = Math.min(Math.min(pos[a1], pos[3 + a1]), Math.min(pos[6 + a1], pos[9 + a1]));
        float minB = Math.min(Math.min(pos[a2], pos[3 + a2]), Math.min(pos[6 + a2], pos[9 + a2]));
        int ma = roundInt(minA), mb = roundInt(minB);
        if (!near(minA, ma) || !near(minB, mb)) return R_SHAPE;
        int b0 = positive ? p - 1 : p;
        bx = axis == 0 ? b0 : (a1 == 0 ? ma : mb);
        by = axis == 1 ? b0 : (a1 == 1 ? ma : mb);
        bz = axis == 2 ? b0 : (a1 == 2 ? ma : mb);
        if ((bx | by | bz) < 0 || bx > 15 || by > 15 || bz > 15) return R_SHAPE;
        // Köşe eşlemesi: her köşe (s,t) ∈ {0,1}² ve dördü farklı.
        int seen = 0;
        int[] base = BASE[dir], uu = U[dir], vv = V[dir];
        for (int i = 0; i < 4; i++) {
            float rx = pos[3 * i] - (bx + base[0]), ry = pos[3 * i + 1] - (by + base[1]), rz = pos[3 * i + 2] - (bz + base[2]);
            float sf = rx * uu[0] + ry * uu[1] + rz * uu[2];
            float tf = rx * vv[0] + ry * vv[1] + rz * vv[2];
            float off = rx * (1 - uu[0] - vv[0]) + ry * (1 - uu[1] - vv[1]) + rz * (1 - uu[2] - vv[2]);  // düzlem dışı
            int si = roundInt(sf), ti = roundInt(tf);
            if (!near(sf, si) || !near(tf, ti) || !near(off, 0) || (si & ~1) != 0 || (ti & ~1) != 0) return R_SHAPE;
            int k = si == 0 ? (ti == 0 ? 0 : 3) : (ti == 0 ? 1 : 2);
            if ((seen & (1 << k)) != 0) return R_SHAPE;
            seen |= 1 << k;
            s.cornerOfVertex[i] = k;
        }
        // UV: tam sprite köşeleri, 8 yönden biri.
        float du = su1 - su0, dv = sv1 - sv0;
        if (!(du > 0) || !(dv > 0)) return R_UV;
        int sig = 0;
        for (int i = 0; i < 4; i++) {
            float af = (uv[2 * i] - su0) / du, bf = (uv[2 * i + 1] - sv0) / dv;
            int ai = roundInt(af), bi = roundInt(bf);
            if (Math.abs(af - ai) > 1.0e-3F || Math.abs(bf - bi) > 1.0e-3F || (ai & ~1) != 0 || (bi & ~1) != 0) return R_UV;
            sig |= (ai * 2 + bi) << (2 * s.cornerOfVertex[i]);
        }
        int orient = ORIENT_OF[sig] - 1;
        if (orient < 0) return R_UV;
        // Renk: 4 köşe aynı -> palet.
        int col = color[0];
        if (color[1] != col || color[2] != col || color[3] != col) return R_COLOR;
        // AO seviyeleri
        float sh = shade[dir];
        if (!(sh > 0.05F)) return R_AO;
        for (int i = 0; i < 4; i++) {
            float lv = ao[i] / sh;
            int found = -1;
            for (int j = 0; j < AO_LEVELS.length; j++)
                if (Math.abs(lv - AO_LEVELS[j]) < 0.02F) {
                    found = j;
                    break;
                }
            if (found < 0) return R_AO;
            int k = s.cornerOfVertex[i];
            s.ao[k] = found;
            int bl = light[i] & 0xFFFF, sk = (light[i] >>> 16) & 0xFFFF;
            if (bl > 255 || sk > 255) return R_LIGHT;
            s.block[k] = bl;
            s.sky[k] = sk;
        }
        int tint = s.paletteIndex(col);
        if (tint < 0) return R_PALETTE;
        int x = bx, y = by, z = bz, mat = material & 7;
        boolean uniform = true;
        for (int k = 1; k < 4; k++) uniform &= s.block[k] == s.block[0] && s.sky[k] == s.sky[0];
        if (uniform && (s.block[0] & 15) == 0 && (s.sky[0] & 15) == 0) {
            s.pushCompact(encodeCompact(x, y, z, dir, spriteId, orient, mat, tint, s.block[0] >> 4, s.sky[0] >> 4, s.ao));
            return COMPACT;
        }
        long[] w = s.wideSlot();
        encodeWide(x, y, z, dir, spriteId, orient, mat, tint, s.block, s.sky, s.ao, w, 2 * s.nWide);
        s.nWide++;
        return WIDE;
    }

    // ---------------------------------------------------------------- JNI yükleme tamponu

    /** vktUpload için gereken bayt: [palet u32][8'e hizalı][kompakt u64][geniş 2 x u64]. */
    public static int uploadBytes(int nPal, int nCompact, int nWide) {
        return ((nPal * 4 + 7) & ~7) + nCompact * 8 + nWide * 16;
    }

    /** Yerel bayt sırasında yazar; dst konumu 0'dan. Dönüş yazılan bayt. */
    public static int writeUpload(ByteBuffer dst, int[] pal, int nPal, long[] compact, int nCompact, long[] wide, int nWide) {
        ByteBuffer b = dst.duplicate().order(ByteOrder.nativeOrder());
        b.clear();
        for (int i = 0; i < nPal; i++) b.putInt(pal[i]);
        b.position((nPal * 4 + 7) & ~7);
        for (int i = 0; i < nCompact; i++) b.putLong(compact[i]);
        for (int i = 0; i < 2 * nWide; i++) b.putLong(wide[i]);
        return b.position();
    }
}
