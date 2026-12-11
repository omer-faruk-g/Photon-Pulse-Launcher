package com.hybridengine.hud;

import net.minecraft.client.Minecraft;

import org.lwjgl.glfw.GLFW;

/**
 * v3.3 Akıcı Optik Zoom: tuş basılıyken FOV ease-out ile hedef yakınlığa kayar, bırakınca aynı yumuşaklıkla döner.
 * Tuş launcher.json'dan (hud.zoomKey) gelir ve doğrudan GLFW'den okunur: oyun içi tuş atamalarıyla çakışmaz,
 * yeniden atanması gerekmez. Ekran (menü, sohbet) açıkken çalışmaz. Tahsissiz; yalnızca hud.zoom=true iken yüklenir.
 */
public final class OpticZoom {
    private OpticZoom() {}

    private static final float SPEED = 14f;  // ease-out hızı (1/s): ~0,2 s'de hedefin %95'i
    private static int key;
    private static float factor = 4f;
    private static float current = 1f;
    private static long lastNs;
    static volatile boolean forceHeld;  // SelfTestHud
    static volatile float lastApplied = 1f;

    public static void init(HudConfig c) {
        key = c.zoomKey;
        factor = c.zoomFactor;
    }

    private static boolean held() {
        if (forceHeld) return true;
        Minecraft mc = Minecraft.getInstance();
        if (mc.screen != null || mc.player == null) return false;
        long w = mc.getWindow().getWindow();
        return key >= 0 ? GLFW.glfwGetKey(w, key) == GLFW.GLFW_PRESS : GLFW.glfwGetMouseButton(w, -key - 1) == GLFW.GLFW_PRESS;
    }

    /** Kare başına (getFov): animasyonu ilerletir, uygulanacak yakınlığı döndürür (1 = yok). */
    public static float update() {
        long now = System.nanoTime();
        float dt = lastNs == 0 ? 0f : Math.min(0.1f, (now - lastNs) / 1e9f);
        lastNs = now;
        float target = held() ? factor : 1f;
        current += (target - current) * (1f - (float) Math.exp(-SPEED * dt));
        if (Math.abs(current - target) < 0.001f) current = target;
        lastApplied = current;
        return current;
    }

    /** Fare hassasiyeti çarpanı: yakınlıkla ters orantılı. */
    public static double sensitivity() {
        return current > 1.0005f ? 1.0 / current : 1.0;
    }

    /** Yakınlaştırırken tekerlek yakınlığı değiştirir; true = olay tüketildi (hotbar kaymaz). */
    public static boolean onScroll(double y) {
        if (y == 0 || !held()) return false;
        factor = Math.max(1.5f, Math.min(50f, factor * (y > 0 ? 1.15f : 1f / 1.15f)));
        return true;
    }

    static float factor() {
        return factor;
    }
}
