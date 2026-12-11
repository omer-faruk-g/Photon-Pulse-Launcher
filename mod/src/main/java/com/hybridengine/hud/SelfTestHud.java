package com.hybridengine.hud;

import java.nio.file.Files;
import java.nio.file.Path;

import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.loader.api.FabricLoader;
import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientLevel;

import org.slf4j.LoggerFactory;

/**
 * v3.3 PvP HUD öz testi: yalnızca -Dhybridengine.selftest.hud=true ile (tek oyunculu dünyada, ör.
 * --quickPlaySingleplayer). Uygulanan mixin'ler launcher seçimiyle aynı mı, kapalı modüllerin sınıfları yüklenmemiş mi,
 * ping/pong ve zoom kancaları gerçekten çalışıyor mu, HUD çiziliyor mu. Sonuç: log ("SELFTEST HUD") ve
 * hybridengine/selftest/hud.txt; sonra oyun kaydedip kapanır.
 */
public final class SelfTestHud {
    private SelfTestHud() {}

    public static final boolean ON = Boolean.getBoolean("hybridengine.selftest.hud");
    private static int tick;
    private static boolean done;
    private static final StringBuilder out = new StringBuilder();
    private static int fails;

    private static int cpsNow = -1;

    public static void start(HudConfig c) {
        PingProbe.allowLocal = true;
        ClientTickEvents.END_CLIENT_TICK.register(mc -> step(mc, c));
    }

    private static void check(boolean ok, String what) {
        if (!ok) fails++;
        String line = (ok ? "OK   " : "HATA ") + what;
        out.append(line).append('\n');
        LoggerFactory.getLogger("HybridEngine").info("SELFTEST HUD {}", line);
    }

    private static void step(Minecraft mc, HudConfig c) {
        if (done || mc.player == null || mc.level == null) return;
        tick++;
        if (tick == 100 && c.zoom) OpticZoom.forceHeld = true;
        if (tick == 100 && c.cps) {
            for (int i = 0; i < 5; i++) CpsCounter.onPress(0, 1);
            cpsNow = CpsCounter.left();
        }
        if (tick < 160) return;
        done = true;
        String applied = System.getProperty("hybridengine.hud.applied", "");
        check(applied.contains("CpsMouseMixin") == c.cps, "CPS mixin uygulandi = " + c.cps);
        check(applied.contains("PingPongMixin") == c.ping, "Ping mixin uygulandi = " + c.ping);
        check(applied.contains("ZoomFovMixin") == c.zoom && applied.contains("ZoomMouseMixin") == c.zoom,
                "Zoom mixin'leri uygulandi = " + c.zoom);
        if (c.cps || c.ping) check(PvpHud.frames > 0, "PvP HUD cizildi (" + PvpHud.frames + " kare)");
        if (c.cps) check(cpsNow == 5 && CpsCounter.left() == 0, "CPS halkasi: 5 tik sayildi, 1 sn sonra dustu (" + cpsNow + ")");
        if (c.ping) check(PingProbe.hooked && PingProbe.lastRtt() >= 0, "ping/pong olculdu: " + PingProbe.lastRtt() + " ms");
        if (c.zoom) {
            check(OpticZoom.lastApplied > OpticZoom.factor() * 0.95f, "zoom FOV kancasi: " + OpticZoom.lastApplied + "x");
            OpticZoom.forceHeld = false;
        }
        out.append("uygulanan: ").append(applied).append('\n');
        out.append(fails == 0 ? "SONUC: tum HUD testleri gecti\n" : "SONUC: " + fails + " hata\n");
        LoggerFactory.getLogger("HybridEngine").info("SELFTEST HUD SONUC: {} hata", fails);
        try {
            Path dir = FabricLoader.getInstance().getGameDir().resolve("hybridengine").resolve("selftest");
            Files.createDirectories(dir);
            Files.writeString(dir.resolve("hud.txt"), out.toString());
        } catch (Exception e) {
            LoggerFactory.getLogger("HybridEngine").warn("hud.txt yazilamadi", e);
        }
        mc.level.disconnect(ClientLevel.DEFAULT_QUIT_MESSAGE);
        mc.disconnectWithSavingScreen();
        mc.stop();
    }
}
