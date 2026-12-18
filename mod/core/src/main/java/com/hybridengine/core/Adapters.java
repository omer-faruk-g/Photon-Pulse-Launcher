package com.hybridengine.core;

import net.fabricmc.loader.api.FabricLoader;

/**
 * v4.0 evrensel jar: çalışan Minecraft sürümüne göre hangi adaptörün yükleneceğini seçer. Bu sınıf (ve core paketi)
 * Minecraft sınıflarına dokunmaz; mixin eklentilerinden de güvenle çağrılır.
 *
 * Adaptörler: v1_21_4 (1.21.4), v1_21_8 (1.21.7-1.21.8, tam HybridEngine), v1_21_11 (1.21.11), v26_4 (26.4.x);
 * v7.2: lite (diğer tüm Fabric 1.14+ sürümleri, 26.x ve Legacy Fabric 1.3.2 - 1.13.2; bkz. com.hybridengine.lite).
 * Launcher tarafı: launcher/src/engine_inst.cpp engine_supports() ile aynı liste.
 */
public final class Adapters {
    public static final String V1_21_4 = "v1_21_4", V1_21_8 = "v1_21_8", V1_21_11 = "v1_21_11", V26_4 = "v26_4";
    /** v7.2: HybridEngine Lite (yansıma ile, Minecraft'a derleme bağı yok): tam adaptörü olmayan diğer sürümler. */
    public static final String LITE = "lite";
    /** Legacy Fabric'in desteklediği (ve Lite ad tablosunda olan) 1.14 öncesi sürümler. */
    static final java.util.Set<String> LEGACY = java.util.Set.of("1.3.1", "1.3.2", "1.4.2", "1.4.4", "1.4.5", "1.4.6", "1.4.7", "1.5.1", "1.5.2", "1.6.1", "1.6.2", "1.6.4", "1.7.2", "1.7.3", "1.7.4", "1.7.5", "1.7.6", "1.7.7", "1.7.8", "1.7.9", "1.7.10", "1.8", "1.8.1", "1.8.2", "1.8.3", "1.8.4", "1.8.5", "1.8.6", "1.8.7", "1.8.8", "1.8.9", "1.9.4", "1.10.2", "1.11.2", "1.12.2", "1.13.2");
    private static String id;
    private static String mc;

    private Adapters() {}

    /** Çalışan Minecraft sürümü (ör. "1.21.8", "26.4"). */
    public static synchronized String minecraft() {
        if (mc == null) {
            mc = FabricLoader.getInstance().getModContainer("minecraft")
                    .map(c -> c.getMetadata().getVersion().getFriendlyString()).orElse("");
        }
        return mc;
    }

    /** Etkin adaptör kimliği; desteklenmeyen sürümde null (mod yalnızca uyarı yazar, oyun etkilenmez). */
    public static synchronized String id() {
        if (id == null) id = forVersion(minecraft());
        return id.isEmpty() ? null : id;
    }

    public static boolean is(String adapter) {
        return adapter.equals(id());
    }

    /**
     * Lite ad alanı: "i" (Fabric intermediary, 1.14 - 1.21.11), "o" (26.x Mojang adları), "l:<sürüm>" (Legacy Fabric).
     */
    public static String liteNamespace() {
        return liteNamespace(minecraft());
    }

    static String liteNamespace(String v) {
        String b = base(v);
        if (cmp(b, "26") >= 0) return "o";
        if (cmp(b, "1.14") >= 0) return "i";
        return "l:" + b;
    }

    /** "1.21.10" > "1.21.7", "26.1" > "1.21.11"; sayısal olmayan parçalar 0. Launcher'daki version_cmp ile aynı. */
    static int cmp(String a, String b) {
        String[] x = a.split("\\."), y = b.split("\\.");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            int p = i < x.length ? num(x[i]) : 0, q = i < y.length ? num(y[i]) : 0;
            if (p != q) return p < q ? -1 : 1;
        }
        return 0;
    }

    private static int num(String s) {
        int n = 0;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c >= '0' && c <= '9') n = n * 10 + (c - '0');
        }
        return n;
    }

    private static String base(String v) {
        int cut = v.length();
        for (int i = 0; i < v.length(); i++) {
            char c = v.charAt(i);
            if (c == '-' || c == '+' || c == ' ') {
                cut = i;
                break;
            }
        }
        return v.substring(0, cut);
    }

    /** Sürüm metninden adaptör ("" = desteklenmiyor). Ön sürüm ekleri ("-rc-1", "+build") yok sayılır. */
    static String forVersion(String v) {
        int cut = v.length();
        for (int i = 0; i < v.length(); i++) {
            char c = v.charAt(i);
            if (c == '-' || c == '+' || c == ' ') {
                cut = i;
                break;
            }
        }
        v = v.substring(0, cut);
        switch (v) {
            case "1.21.4":
                return V1_21_4;
            case "1.21.7":
            case "1.21.8":
                return V1_21_8;
            case "1.21.11":
                return V1_21_11;
            default:
                if (v.equals("26.4") || v.startsWith("26.4.")) return V26_4;
                // v7.2: diğer her Fabric sürümü (1.14+) ve Legacy Fabric sürümleri Lite ile
                return cmp(v, "1.14") >= 0 || LEGACY.contains(v) ? LITE : "";
        }
    }
}
