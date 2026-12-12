package com.hybridengine.core;

import net.fabricmc.loader.api.FabricLoader;

/**
 * v4.0 evrensel jar: çalışan Minecraft sürümüne göre hangi adaptörün yükleneceğini seçer. Bu sınıf (ve core paketi)
 * Minecraft sınıflarına dokunmaz; mixin eklentilerinden de güvenle çağrılır.
 *
 * Adaptörler: v1_21_4 (1.21.4), v1_21_8 (1.21.7-1.21.8, tam HybridEngine), v1_21_11 (1.21.11), v26_4 (26.4.x).
 * Launcher tarafı: launcher/src/engine_inst.cpp engine_supports() ile aynı liste.
 */
public final class Adapters {
    public static final String V1_21_4 = "v1_21_4", V1_21_8 = "v1_21_8", V1_21_11 = "v1_21_11", V26_4 = "v26_4";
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
                return v.equals("26.4") || v.startsWith("26.4.") ? V26_4 : "";
        }
    }
}
