package com.hybridengine.core;

/**
 * Adaptörün (sürüme özel kodun) çekirdeğe verdiği küçük arayüz. Çekirdek Minecraft sınıflarını hiç görmez; her
 * Minecraft sürümündeki ad farkları yalnızca adaptörde çözülür.
 */
public interface Host {
    /** Pencere tanıtıcısı (26.4'ten önce GLFW, 26.4'te SDL; 0: yok). */
    long window();

    /**
     * Tuş ya da fare düğmesi basılı mı (yoklama; olay geri çağrısı kurmaz). Kodlar KeyNames'teki GLFW kodlarıdır, fare
     * negatif: -1 sol, -2 sağ, -3 orta. GLFW'siz sürümlerin (26.4: SDL) adaptörü bunu ezer.
     */
    default boolean down(int code) {
        long w = window();
        if (w == 0 || code == Integer.MIN_VALUE) return false;
        if (code < 0) return org.lwjgl.glfw.GLFW.glfwGetMouseButton(w, -code - 1) == org.lwjgl.glfw.GLFW.GLFW_PRESS;
        return org.lwjgl.glfw.GLFW.glfwGetKey(w, code) == org.lwjgl.glfw.GLFW.GLFW_PRESS;
    }

    /** Bir ekran (sohbet, menü, envanter) açık mı: açıkken kısa komut ve kart tuşları çalışmaz. */
    boolean screenOpen();

    /** Dünyada mıyız (oyuncu var mı). */
    boolean inWorld();

    /** "/" olmadan komut gönderir (ör. "hub"). */
    void sendCommand(String command);

    /** Oyuncuya kısa durum mesajı (eylem çubuğu). */
    void notify(String message);

    /** Minecraft'ın kendi FPS sayacı. */
    int fps();

    /** GPU adı (OpenGL: GL_RENDERER). */
    String gpu();

    /** "OpenGL" ya da "Vulkan". */
    String renderer();

    /** Oyuncu adı. */
    String player();

    /** Sunucu gecikmesi (ms); bilinmiyorsa -1. */
    int ping();

    /**
     * v5.0: OpenGL bilgisi (GL bağlamı olan render thread'inden; yalnızca çizici OpenGL iken çağrılır).
     * GL adaptörleri GlQuery.read() döndürür.
     */
    default FeatureGate.GlInfo glInfo() {
        return FeatureGate.GlInfo.NONE;
    }

    /** v5.0: bu adaptörün sunduğu çizim özellikleri (FeatureGate.F_* bitleri). */
    default int gfxFeatures() {
        return 0;
    }

    /** v5.0: FeatureGate kararı (izin verilen bitler). Render thread'inden ya da yoklama thread'inden çağrılabilir. */
    default void gfxApplied(int allowed) {}

    /** v7.4 HUD: oyuncu konumu {x, y, z}; dünya yoksa ya da adaptör desteklemiyorsa null. */
    default double[] position() {
        return null;
    }

    /** v7.4 HUD: oyuncunun yaw açısı (derece); bilinmiyorsa NaN. */
    default float yaw() {
        return Float.NaN;
    }

    /** v7.4 HUD: dünyanın gün zamanı (tik, toplam); bilinmiyorsa -1. */
    default long dayTime() {
        return -1;
    }
}
