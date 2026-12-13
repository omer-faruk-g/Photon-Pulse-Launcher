package com.hybridengine.core;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * v6.0 Android kuralları: masaüstü FeatureGate kararının üstüne uygulanır, yalnızca kapatır, asla açmaz.
 * PPL Android istemcisi oyunu şu sistem özellikleriyle başlatır (başka launcher'larda yoklar, kural yine geçerli):
 * {@code ppl.android=true}, {@code ppl.renderer=<ngGl4es|gl4es|zink|mobileglues|virgl|freedreno|panfrost|vulkan>},
 * {@code ppl.gpu=<adreno|mali|powervr|xclipse|other>}, {@code ppl.safeMode=true} (önceki açılış motor yüzünden çöktüyse).
 */
public final class MobileGate {
    private MobileGate() {}

    /** Android'deki istemci profili. */
    public record Profile(boolean android, String renderer, String gpu, boolean safeMode) {
        public static Profile fromSystem(boolean android) {
            return new Profile(android || Boolean.getBoolean("ppl.android"),
                    System.getProperty("ppl.renderer", "").toLowerCase(Locale.ROOT),
                    System.getProperty("ppl.gpu", "").toLowerCase(Locale.ROOT),
                    Boolean.getBoolean("ppl.safeMode"));
        }
    }

    /** Masaüstü sonucuna mobil kısıtları uygular. Masaüstünde (android=false) sonucu aynen döndürür. */
    static FeatureGate.Result restrict(FeatureGate.Result r, GraphicsBackendDetector.Backend b, Profile p) {
        if (!p.android()) return r;
        int ok = r.allowed();
        List<String> why = new ArrayList<>(r.disabled());
        ok = off(ok, FeatureGate.F_FRAMEGEN, "Android'de desteklenmiyor", why);
        ok = off(ok, FeatureGate.F_HIZ, "Android'de desteklenmiyor", why);
        if (!scaleSafe(b, p.renderer())) {
            ok = off(ok, FeatureGate.F_RENDER_SCALE, "bu mobil GL katmaninda guvenli degil", why);
            ok = off(ok, FeatureGate.F_CAS, "bu mobil GL katmaninda guvenli degil", why);
        }
        if (p.safeMode()) {  // önceki açılış motor yüzünden çöktü: yalnızca HUD ve kısa komutlar kalsın
            for (int f : new int[] {FeatureGate.F_RENDER_SCALE, FeatureGate.F_CAS, FeatureGate.F_PLAYER_CULL, FeatureGate.F_ZOOM})
                ok = off(ok, f, "guvenli mod", why);
        }
        if (ok == r.allowed()) return r;
        String json = r.json().replace("\"allowed\":" + r.allowed(), "\"allowed\":" + ok);
        if (!json.contains("\"mobile\"") && json.endsWith("}"))
            json = json.substring(0, json.length() - 1) + ",\"mobile\":true}";
        return new FeatureGate.Result(ok, json, r.detail(), why);
    }

    /** Render ölçeği ve CAS yalnızca yerel Vulkan (26.x) ya da Zink üstünde, ham FBO blit'i güvenilir olan yolda. */
    static boolean scaleSafe(GraphicsBackendDetector.Backend b, String renderer) {
        if (b == GraphicsBackendDetector.Backend.VULKAN) return true;
        return b == GraphicsBackendDetector.Backend.OPENGL && renderer.equals("zink");
    }

    private static int off(int ok, int f, String reason, List<String> why) {
        if ((ok & f) == 0) return ok;
        why.add(FeatureGate.name(f) + ": " + reason);
        return ok & ~f;
    }
}
