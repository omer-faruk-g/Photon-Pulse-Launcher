package com.hybridengine.core;

/**
 * 7.5 doku akışı + BC7 kararı (Minecraft'tan bağımsız, birim testli). Blok atlası yüklenince bir kez:
 * <ul>
 * <li>{@code texture.compress=auto} (varsayılan): yalnızca büyük atlaslarda (en az {@link #AUTO_MIN_TEXELS} doku
 * pikseli, ör. 64x ve üstü paketler). Vanilla 16x atlas (1024x512) dokunulmaz: piksel sanatı birebir kalsın.</li>
 * <li>{@code on}: her boyutta, {@code off}: hiç.</li>
 * </ul>
 * Akış (VRAM bütçesi): sürücü boş VRAM'i bildiriyorsa (NVX/ATI) ve sıkıştırılmış atlas boş belleğin yarısından büyükse
 * en büyük mip seviyesi GPU'ya hiç yüklenmez (4'te 1 bellek); uzaktaki/küçük çizimler zaten alt seviyeleri örnekler.
 */
public final class TexturePolicy {
    private TexturePolicy() {}

    public static final long AUTO_MIN_TEXELS = 4096L * 4096L;

    public enum Mode { OFF, ON, AUTO }

    public static Mode parse(String s) {
        if (s == null) return Mode.AUTO;
        return switch (s.trim().toLowerCase(java.util.Locale.ROOT)) {
            case "on", "true", "bc7" -> Mode.ON;
            case "off", "false" -> Mode.OFF;
            default -> Mode.AUTO;
        };
    }

    /** Sıkıştırılsın mı? bptc: sürücü BC7 destekliyor mu. */
    public static boolean compress(Mode m, int w, int h, boolean bptc) {
        if (!bptc || m == Mode.OFF || w < 4 || h < 4) return false;
        return m == Mode.ON || (long) w * h >= AUTO_MIN_TEXELS;
    }

    /** levels mip seviyeli atlasın sıkıştırılmış toplam boyutu (bayt), ilk 'skip' seviye hariç. */
    public static long compressedBytes(int w, int h, int levels, int skip) {
        long t = 0;
        for (int m = skip; m < levels; m++) t += Bc7.levelBytes(Math.max(1, w >> m), Math.max(1, h >> m));
        return t;
    }

    /**
     * Atlanacak üst seviye sayısı (0 ya da 1). freeKb <= 0: sürücü bilmiyor -> 0. levels == 1 (mip yok) -> 0.
     */
    public static int skipTop(int w, int h, int levels, long freeKb) {
        if (freeKb <= 0 || levels < 2) return 0;
        long full = compressedBytes(w, h, levels, 0);
        return full > freeKb * 1024L / 2 ? 1 : 0;
    }
}
