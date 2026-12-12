package com.hybridengine.core;

/**
 * Yeni adaptörlerin (1.21.4, 1.21.11, 26.4) HUD satırları: FPS, CPS, ping ve v5.0 grafik motoru. Metinler 4 Hz yenilenir (kare başına
 * String tahsisi yok); çizim adaptörde, sürümün kendi GUI API'siyle yapılır. Kapalı modül için satır üretilmez.
 */
public final class HudLines {
    private static final long PERIOD_NS = 250_000_000L;
    private final CoreConfig cfg;
    private final String[] lines = new String[4];
    private int count;
    private long next, winStart;
    private int frames, fps;

    public HudLines(CoreConfig cfg) {
        this.cfg = cfg;
    }

    public boolean any() {
        return cfg.hudFps || cfg.hudCps || cfg.hudPing || cfg.hudBackend;
    }

    /** Her karede (HUD çizilirken). Dönüş: çizilecek satır sayısı; satırlar line(i). */
    public int update(Host h) {
        long now = System.nanoTime();
        frames++;
        if (winStart == 0) winStart = now;
        if (now - winStart >= 1_000_000_000L) {
            fps = (int) Math.round(frames * 1e9 / (now - winStart));
            frames = 0;
            winStart = now;
        }
        if (now < next) return count;
        next = now + PERIOD_NS;
        count = 0;
        if (cfg.hudFps) lines[count++] = "FPS: " + fps;
        CpsMeter c = Features.cps();
        if (cfg.hudCps && c != null) lines[count++] = "CPS: " + c.left() + " | " + c.right();
        if (cfg.hudPing) {
            int p = h.ping();
            lines[count++] = p < 0 ? "Ping: -" : "Ping: " + p + " ms";
        }
        if (cfg.hudBackend && FeatureGate.ready()) lines[count++] = FeatureGate.hudLine();  // önceden kurulmuş metin
        return count;
    }

    public String line(int i) {
        return lines[i];
    }

    public int fps() {
        return fps;
    }
}
