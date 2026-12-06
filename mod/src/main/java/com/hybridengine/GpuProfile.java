package com.hybridengine;

import java.util.Locale;

import org.lwjgl.glfw.GLFW;
import org.lwjgl.opengl.GL11;

/**
 * GPU üreticisi (GL_VENDOR / GL_RENDERER) + pencere platformu (glfwGetPlatform) algılama ve GL hata kalkanı.
 * <p>
 * Kalkan her üreticide açıktır: ölçek (WorldTarget) ve kare üretimi (FrameGen) kurulumdan / yeniden boyutlanmadan
 * sonraki ilk {@link #CHECKS} kullanımda glGetError ile denetlenir, FBO bağlanınca glCheckFramebufferStatus okunur.
 * Hata görülürse yalnızca o özellik kapanır, oyun vanilla yoldan sürer (launcher ayarlarına dokunulmaz). Denetim
 * bitince kare başına maliyet sıfırdır (glGetError bazı sürücülerde boru hattını boşaltır, kalıcı çağrılmaz).
 * <p>
 * Üreticiye özel ayar ({@code gpu.profile=auto}) yalnızca ölçülmüş / gerekçeli durumlarda uygulanır; bkz.
 * {@link #applyDefaults}. NVIDIA "threaded optimization" bilerek zorlanmaz: Sodium onu takılma/çökme yüzünden
 * kapatır, bu karar Sodium'a bırakılır.
 */
public final class GpuProfile {
    private GpuProfile() {}

    public enum Vendor { NVIDIA, AMD, INTEL, SOFTWARE, OTHER }

    /** İlk kullanımlarda GL hata denetimi sayısı. */
    public static final int CHECKS = 3;

    public static boolean auto = true;  // gpu.profile=auto
    public static Vendor vendor = Vendor.OTHER;
    public static String renderer = "";
    public static String platform = "";
    /** F3 satırı (algılamada bir kez kurulur; kare döngüsünde tahsis yok). */
    public static String summary = "";
    private static String fallbacks = "";

    /** Render thread'i, GL bağlamı açıkken bir kez. */
    public static void detect() {
        String v = str(GL11.GL_VENDOR), r = str(GL11.GL_RENDERER), ver = str(GL11.GL_VERSION);
        vendor = classify(v, r);
        int cut = r.indexOf('/');  // "NVIDIA GeForce GTX 1660 Ti with Max-Q Design/PCIe/SSE2"
        renderer = cut > 0 ? r.substring(0, cut) : r;
        platform = platformName();
        String applied = auto ? applyDefaults() : "kapali (gpu.profile=off)";
        HybridEngineClient.LOG.info("GPU profili | uretici {} | GL_VENDOR {} | GL_RENDERER {} | GL {} | platform {} | ayar: {}",
                vendor, v, r, ver, platform, applied);
        rebuild();
    }

    /** GL_VENDOR / GL_RENDERER metninden üretici (Windows sürücüleri, Mesa, WSL d3d12 metinleri). */
    static Vendor classify(String vendorStr, String rendererStr) {
        String s = (vendorStr + ' ' + rendererStr).toLowerCase(Locale.ROOT);
        if (s.contains("llvmpipe") || s.contains("softpipe") || s.contains("swiftshader") || s.contains("software rasterizer"))
            return Vendor.SOFTWARE;
        if (s.contains("nvidia") || s.contains("nouveau")) return Vendor.NVIDIA;
        if (s.contains("amd") || s.contains("ati technologies") || s.contains("radeon")) return Vendor.AMD;
        if (s.contains("intel")) return Vendor.INTEL;
        return Vendor.OTHER;
    }

    // Üreticiye özel varsayılanlar. Yalnızca gerekçesi olanlar: ölçülmeden "hızlandırma" eklenmez.
    private static String applyDefaults() {
        if (vendor == Vendor.SOFTWARE) {
            // Yazılım rasterleştirici: kare üretiminin iki tam kare kopyası CPU'da yapılır, kazanç yok.
            if (FrameGen.enabled) {
                FrameGen.enabled = false;
                return "yazilim GPU: kare uretimi kapatildi";
            }
            return "yazilim GPU";
        }
        return "standart yol";
    }

    /** Bir özellik kalkan nedeniyle kapandı: F3 satırına ve loga eklenir. */
    public static void fallback(String feature, String why) {
        HybridEngineClient.LOG.warn("GPU kalkani: {} kapatildi ({}) | {} {}", feature, why, vendor, renderer);
        fallbacks = fallbacks.isEmpty() ? feature : fallbacks + ", " + feature;
        rebuild();
    }

    /** Başkasından kalan GL hatalarını temizler (denetim yalnızca bizim çağrılarımızı ölçsün). */
    public static void drainErrors() {
        for (int i = 0; i < 16 && GL11.glGetError() != GL11.GL_NO_ERROR; i++) { /* boşalt */ }
    }

    /** 0: hata yok; aksi halde ilk GL hata kodu. */
    public static int error() {
        return GL11.glGetError();
    }

    private static void rebuild() {
        StringBuilder sb = new StringBuilder(96);
        sb.append("GPU profili: ").append(vendor).append(" | platform ").append(platform)
                .append(" | kalkan ").append(fallbacks.isEmpty() ? "temiz" : "kapatilan: " + fallbacks);
        summary = sb.toString();
    }

    private static String str(int name) {
        String s = GL11.glGetString(name);
        return s == null ? "" : s;
    }

    private static String platformName() {
        try {
            return switch (GLFW.glfwGetPlatform()) {
                case GLFW.GLFW_PLATFORM_WIN32 -> "Win32";
                case GLFW.GLFW_PLATFORM_COCOA -> "Cocoa";
                case GLFW.GLFW_PLATFORM_WAYLAND -> "Wayland";
                case GLFW.GLFW_PLATFORM_X11 -> System.getenv("WAYLAND_DISPLAY") != null ? "X11 (XWayland)" : "X11";
                default -> "bilinmiyor";
            };
        } catch (Throwable t) {  // eski GLFW: glfwGetPlatform yok
            return "bilinmiyor";
        }
    }
}
