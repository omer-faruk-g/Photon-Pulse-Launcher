package com.hybridengine.core;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

import com.hybridengine.NativeBridge;
import com.hybridengine.core.GraphicsBackendDetector.Backend;

/**
 * v5.0 özellik kapıları: algılanan grafik motoruna (OpenGL / Vulkan / VulkanMod) ve sürücü yeteneklerine göre hangi
 * çizim özelliğinin açılabileceğine native motor (native/src/gfx) karar verir; motor yoksa aynı kurallar burada
 * Java'da uygulanır. Sonuç hybridengine/backend.json'a yazılır (launcher okur), kapatılan her özellik için log'a tek
 * satır uyarı düşer. Oyun başında bir kez; Vulkan sürücü yoklaması arka plan thread'inde. Kare başına maliyet yok.
 */
public final class FeatureGate {
    // native backend.h Feature / Cap ile aynı bitler
    public static final int F_RENDER_SCALE = 1, F_CAS = 2, F_FRAMEGEN = 4, F_HIZ = 8, F_PLAYER_CULL = 16, F_ZOOM = 32;
    public static final int CAP_GL43 = 1 << 9, CAP_GL_COPY_IMAGE = 1 << 12, CAP_GL_COMPUTE = 1 << 13;

    public record GlInfo(int major, int minor, int extra, String renderer) {
        public static final GlInfo NONE = new GlInfo(0, 0, 0, "");
    }

    /** Seçim sonucu: izin verilen özellikler + native ya da Java JSON'u. */
    record Result(int allowed, String json, String detail, List<String> disabled) {}

    private static volatile boolean started, ready;
    private static volatile int allowed = -1;
    private static volatile Backend backend = Backend.UNKNOWN;
    private static volatile String detail = "", hudLine = "", json = "";

    private FeatureGate() {}

    /** Features.tick'ten: çizici hazırsa bir kez karar verir. Dönüş: karar süreci başladı mı. */
    static boolean tryResolve(Host h) {
        if (started) return true;
        boolean vm = GraphicsBackendDetector.vulkanModLoaded();
        Backend b = GraphicsBackendDetector.classify(h.renderer(), vm);
        if (b == Backend.UNKNOWN) return false;  // 26.4: Minecraft'ın grafik cihazı henüz hazır değil
        started = true;
        GlInfo gl = b == Backend.OPENGL ? h.glInfo() : GlInfo.NONE;  // Vulkan'da GL bağlamı yok: GL'e dokunma
        int req = h.gfxFeatures();
        String device = b == Backend.VULKAN_MOD ? "" : h.gpu();
        MobileGate.Profile mp = MobileGate.Profile.fromSystem(NativeBridge.isAndroid());
        apply(h, b, MobileGate.restrict(select(b, req, gl, device, false), b, mp), false);
        if (b != Backend.OPENGL) {  // oyun zaten Vulkan'da çalışıyor: sürücü yoklaması güvenli, ama arka planda
            Thread t = new Thread(() -> apply(h, b, MobileGate.restrict(select(b, req, gl, device, true), b, mp), true), "HybridEngine-gfx");
            t.setDaemon(true);
            t.start();
        }
        return true;
    }

    private static Result select(Backend b, int req, GlInfo gl, String device, boolean probe) {
        ByteBuffer out = ByteBuffer.allocateDirect(8192);
        try {
            int a = NativeBridge.gfxSelect(b.code, req, gl.major(), gl.minor(), gl.extra(), gl.renderer(), device, probe, out);
            if (a >= 0) {
                String j = cString(out);
                return new Result(a, j, Json.field(j, "detail"), Json.strings(j, "disabled"));
            }
            ClientBoot.LOG.warn("Grafik motoru secimi native hata {}: Java kurallari kullaniliyor", a);
        } catch (Throwable t) {  // motor yüklenmedi ya da eski engine.dll (UnsatisfiedLinkError)
            // sessiz: Java kuralları aynı sonucu verir, yalnızca sürücü yoklaması olmaz
        }
        return fallback(b, req, gl);
    }

    /** Native kuralların Java karşılığı (gfx_test ile aynı senaryolar CoreTest'te). */
    static Result fallback(Backend b, int req, GlInfo gl) {
        List<String> why = new ArrayList<>();
        int ok = req;
        String det = "";
        switch (b) {
            case OPENGL -> {
                String r = gl.renderer().toLowerCase(java.util.Locale.ROOT);
                if (r.contains("zink")) det = "Zink";
                boolean gl30 = gl.major() >= 3, gl43 = gl.major() > 4 || (gl.major() == 4 && gl.minor() >= 3);
                boolean soft = r.contains("llvmpipe") || r.contains("softpipe") || r.contains("swiftshader")
                        || r.contains("software rasterizer") || r.contains("gdi generic");
                if (!gl30) ok = off(ok, F_RENDER_SCALE, "OpenGL 3.0 gerekli", why);
                if (!gl30) ok = off(ok, F_CAS, "OpenGL 3.0 gerekli", why);
                if (!gl43 && (gl.extra() & CAP_GL_COPY_IMAGE) == 0) ok = off(ok, F_FRAMEGEN, "OpenGL 4.3 ya da ARB_copy_image gerekli", why);
                if (!gl43 && (gl.extra() & CAP_GL_COMPUTE) == 0) ok = off(ok, F_HIZ, "OpenGL 4.3 ya da ARB compute gerekli", why);
                if (soft) {
                    ok = off(ok, F_FRAMEGEN, "yazilim cizicide kazanc yok", why);
                    ok = off(ok, F_HIZ, "yazilim cizicide kazanc yok", why);
                }
            }
            case VULKAN -> {
                ok = off(ok, F_FRAMEGEN, "Vulkan'da henuz yok (v5.2 arastirmasi)", why);
                ok = off(ok, F_HIZ, "Vulkan'da henuz yok (v5.1)", why);
            }
            case VULKAN_MOD -> {
                det = "VulkanMod";
                for (int f : new int[] {F_RENDER_SCALE, F_CAS, F_FRAMEGEN, F_HIZ})
                    ok = off(ok, f, "VulkanMod kendi cizicisini kullaniyor", why);
            }
            default -> {
                for (int f : new int[] {F_RENDER_SCALE, F_CAS, F_FRAMEGEN, F_HIZ}) ok = off(ok, f, "cizici bilinmiyor", why);
            }
        }
        StringBuilder sb = new StringBuilder(256);
        sb.append("{\"backend\":").append(Json.q(b.label)).append(",\"kind\":").append(b.code)
                .append(",\"detail\":").append(Json.q(det)).append(",\"requested\":").append(req)
                .append(",\"allowed\":").append(ok).append(",\"native\":false,\"disabled\":[");
        for (int i = 0; i < why.size(); i++) sb.append(i > 0 ? "," : "").append(Json.q(why.get(i)));
        sb.append("]}");
        return new Result(ok, sb.toString(), det, why);
    }

    private static int off(int ok, int f, String reason, List<String> why) {
        if ((ok & f) == 0) return ok;
        why.add(name(f) + ": " + reason);
        return ok & ~f;
    }

    static String name(int f) {
        return switch (f) {
            case F_RENDER_SCALE -> "render olcegi";
            case F_CAS -> "CAS keskinlestirme";
            case F_FRAMEGEN -> "kare uretimi";
            case F_HIZ -> "Hi-Z culling";
            case F_PLAYER_CULL -> "oyuncu culling";
            case F_ZOOM -> "zoom";
            default -> "ozellik";
        };
    }

    private static synchronized void apply(Host h, Backend b, Result r, boolean refined) {
        backend = b;
        allowed = r.allowed();
        detail = r.detail();
        boolean showDetail = detail.equals("VulkanMod") || detail.equals("Zink");
        hudLine = "Backend: " + b.label + (showDetail ? " (" + detail + ")" : "");
        CoreConfig cfg = CoreConfig.get();
        String body = r.json().startsWith("{") ? r.json().substring(1) : "}";
        json = "{\"mc\":" + Json.q(Adapters.minecraft()) + ",\"adapter\":" + Json.q(String.valueOf(Adapters.id()))
                + ",\"pref\":" + Json.q(cfg.gfxPref) + ",\"gpu\":" + Json.q(b == Backend.VULKAN_MOD ? "" : safeGpu(h))
                + "," + body;
        Json.write(cfg.dir.resolve("backend.json"), json + "\n");
        if (!refined) {
            ClientBoot.LOG.info("Grafik motoru: {}{} | izinli ozellikler 0x{}", b.label, detail.isEmpty() ? "" : " (" + detail + ")",
                    Integer.toHexString(r.allowed()));
        } else if (!detail.isEmpty()) {
            ClientBoot.LOG.info("Grafik motoru yoklamasi: {} ({}) | izinli ozellikler 0x{}", b.label, detail, Integer.toHexString(r.allowed()));
        }
        if (!refined || b != Backend.OPENGL)
            for (String w : r.disabled()) ClientBoot.LOG.warn("[HybridEngine] {}: {} kapali", b.label, w);
        ready = true;
        h.gfxApplied(r.allowed());
    }

    private static String safeGpu(Host h) {
        try {
            return h.gpu();
        } catch (Throwable t) {
            return "";
        }
    }

    private static String cString(ByteBuffer b) {
        int n = 0;
        while (n < b.capacity() && b.get(n) != 0) n++;
        byte[] a = new byte[n];
        b.get(0, a);
        return new String(a, StandardCharsets.UTF_8);
    }

    /** Karar verildi mi (HUD ve rapor yalnızca bundan sonra backend gösterir). */
    public static boolean ready() {
        return ready;
    }

    /** İzin verilen özellik mi. Karar verilmeden önce false (çizim özelliği karar beklerken açılmaz). */
    public static boolean allows(int feature) {
        int a = allowed;
        return a >= 0 && (a & feature) != 0;
    }

    public static Backend backend() {
        return backend;
    }

    /** "OpenGL", "Vulkan" ya da "" (karar yok). */
    public static String backendName() {
        return ready ? backend.label : "";
    }

    /** "VulkanMod", "Zink", "NVIDIA" (Vulkan sürücüsü) ya da "". */
    public static String detail() {
        return detail;
    }

    /** "Backend: Vulkan" ya da "Backend: OpenGL (Zink)". */
    public static String hudLine() {
        return hudLine;
    }

    /** Test: durumu sıfırlar. */
    static synchronized void reset() {
        started = ready = false;
        allowed = -1;
        backend = Backend.UNKNOWN;
        detail = hudLine = json = "";
    }
}
