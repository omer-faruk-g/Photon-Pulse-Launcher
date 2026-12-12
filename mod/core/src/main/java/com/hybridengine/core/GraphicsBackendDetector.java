package com.hybridengine.core;

import net.fabricmc.loader.api.FabricLoader;

/**
 * v5.0 grafik API algılayıcı: oyunun gerçekte kullandığı çiziciyi belirler. Launcher'ın ne istediğine değil, oyunun
 * ne açtığına bakılır: 26.4+ yerleşik Vulkan (Minecraft'ın GpuDevice bilgisi), VulkanMod (1.21.x) ya da OpenGL.
 * Oyun başında bir kez çalışır; kare başına maliyeti yoktur. Minecraft sınıflarına ve GL'e dokunmaz.
 */
public final class GraphicsBackendDetector {
    /** Native backend.h Kind ile aynı sayılar. */
    public enum Backend {
        UNKNOWN(0, "?"), OPENGL(1, "OpenGL"), VULKAN(2, "Vulkan"), VULKAN_MOD(3, "Vulkan");

        public final int code;
        public final String label;

        Backend(int code, String label) {
            this.code = code;
            this.label = label;
        }
    }

    private static Boolean vulkanMod;

    private GraphicsBackendDetector() {}

    /** VulkanMod (mod kimliği "vulkanmod") yüklü mü. Yüklüyse oyunda GL bağlamı yoktur: GL çağrısı yapılmamalı. */
    public static synchronized boolean vulkanModLoaded() {
        if (vulkanMod == null) {
            boolean v;
            try {
                v = FabricLoader.getInstance().isModLoaded("vulkanmod");
            } catch (Throwable t) {  // test ortamı (Fabric yok)
                v = false;
            }
            vulkanMod = v;
        }
        return vulkanMod;
    }

    /** reported: adaptörün bildirdiği çizici adı (Host.renderer()); boşsa çizici henüz hazır değil. */
    public static Backend classify(String reported, boolean vulkanModLoaded) {
        if (vulkanModLoaded) return Backend.VULKAN_MOD;
        if (reported == null || reported.isBlank()) return Backend.UNKNOWN;
        String r = reported.toLowerCase(java.util.Locale.ROOT);
        if (r.contains("vulkan")) return Backend.VULKAN;
        if (r.contains("opengl") || r.contains("gl")) return Backend.OPENGL;
        return Backend.UNKNOWN;
    }

    /**
     * GL_VERSION metninden ana/alt sürüm: "4.6.0 NVIDIA 551.23", "3.3 (Core Profile) Mesa 24.0", "OpenGL ES 3.2 V@0502".
     * Okunamazsa {0, 0}.
     */
    public static int[] parseGlVersion(String v) {
        if (v == null) return new int[] {0, 0};
        int i = 0, n = v.length();
        while (i < n && !Character.isDigit(v.charAt(i))) i++;
        int major = 0, minor = 0;
        while (i < n && Character.isDigit(v.charAt(i))) major = major * 10 + (v.charAt(i++) - '0');
        if (i < n && v.charAt(i) == '.') {
            i++;
            while (i < n && Character.isDigit(v.charAt(i))) minor = minor * 10 + (v.charAt(i++) - '0');
        }
        if (major > 99 || minor > 99) return new int[] {0, 0};
        return new int[] {major, minor};
    }
}
