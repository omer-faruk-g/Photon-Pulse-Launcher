package com.hybridengine.core;

/**
 * Adaptörün (sürüme özel kodun) çekirdeğe verdiği küçük arayüz. Çekirdek Minecraft sınıflarını hiç görmez; her
 * Minecraft sürümündeki ad farkları yalnızca adaptörde çözülür.
 */
public interface Host {
    /** GLFW pencere tanıtıcısı (0: yok). */
    long window();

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
}
