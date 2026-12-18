package com.hybridengine.hud;

import com.hybridengine.HybridEngineClient;

import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.rendering.v1.hud.HudElementRegistry;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.resources.ResourceLocation;

/**
 * v3.3 PvP HUD: sol üstte, HybridEngine satırlarının altında CPS ve Ping (sağ üst köşe iksir simgelerinindir).
 * FPS satırı HybridEngineClient'ın mevcut sade satırıdır.
 * Yalnızca launcher'da işaretlenen modüller kaydedilir: hiçbiri işaretli değilse bu sınıf hiç yüklenmez.
 * Metinler 5 Hz'de ve yalnızca değer değişince yeniden kurulur; karede tahsis yok.
 */
public final class PvpHud {
    private PvpHud() {}

    private static final long PERIOD_NS = 200_000_000L;
    private static final int COLOR = 0xFFFFFFFF;
    private static boolean cps, ping;
    private static long nextNs;
    private static int cpsL = -1, cpsR = -1;
    private static long pingMs = Long.MIN_VALUE;
    private static String cpsText = "", pingText = "";
    static volatile int frames;  // SelfTestHud: HUD gerçekten çizildi

    public static void init(HudConfig c) {
        cps = c.cps;
        ping = c.ping;
        if (c.zoom) OpticZoom.init(c);
        if (c.ping) ClientTickEvents.END_CLIENT_TICK.register(PingProbe::tick);
        if (cps || ping)
            HudElementRegistry.addLast(ResourceLocation.fromNamespaceAndPath("hybridengine", "pvp"), PvpHud::render);
    }

    /** v7.4: ana bloğun altında bu sınıfın kullandığı satır sayısı (ExtraHud otomatik konumları için). */
    public static int lineCount() {
        return (cps ? 1 : 0) + (ping && !pingText.isEmpty() ? 1 : 0);
    }

    private static void render(GuiGraphics g, DeltaTracker delta) {
        Minecraft mc = Minecraft.getInstance();
        if (mc.getDebugOverlay().showDebugScreen()) return;  // F3 sağ sütunuyla çakışmasın
        long now = System.nanoTime();
        if (now - nextNs >= 0) {
            nextNs = now + PERIOD_NS;
            refresh(mc);
        }
        frames++;
        int y = HybridEngineClient.hudNextY, x = HybridEngineClient.hudX;
        if (cps) {
            g.drawString(mc.font, cpsText, x, y, COLOR, true);
            y += 10;
        }
        if (ping && !pingText.isEmpty()) g.drawString(mc.font, pingText, x, y, COLOR, true);
    }

    private static void refresh(Minecraft mc) {
        if (cps) {
            int l = CpsCounter.left(), r = CpsCounter.right();
            if (l != cpsL || r != cpsR) {
                cpsL = l;
                cpsR = r;
                cpsText = "CPS: " + l + " | " + r;
            }
        }
        if (ping) {
            long p = PingProbe.ping(mc);
            if (p != pingMs) {
                pingMs = p;
                pingText = p == -2 ? "" : p < 0 ? "Ping: ?" : "Ping: " + p + " ms";
            }
        }
    }
}
