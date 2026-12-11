package com.hybridengine.hud;

import net.minecraft.Util;
import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.client.multiplayer.PlayerInfo;
import net.minecraft.network.protocol.ping.ServerboundPingRequestPacket;

/**
 * v3.3 Ping: saniyede bir oyun içi ping isteği gönderir, pong gelince gerçek gidiş-dönüş süresi (ms) ölçülür.
 * Sunucu yanıt vermiyorsa (bazı proxy'ler) tab listesindeki sunucu tahminine düşer. Tek oyunculuda gösterilmez.
 */
public final class PingProbe {
    private PingProbe() {}

    private static final int PERIOD_TICKS = 20;
    private static final long STALE_MS = 5000;
    private static int ticks;
    private static volatile long lastRtt = -1, lastAt;
    static volatile boolean hooked;  // SelfTestHud
    static boolean allowLocal;       // SelfTestHud: entegre sunucuda da ölç

    /** İstemci tick'i (yalnızca hud.ping=true iken kayıtlı). */
    public static void tick(Minecraft mc) {
        if (++ticks < PERIOD_TICKS) return;
        ticks = 0;
        ClientPacketListener c = mc.getConnection();
        if (c == null || (mc.getSingleplayerServer() != null && !allowLocal)) return;
        c.send(new ServerboundPingRequestPacket(Util.getMillis()));
    }

    /** Ağ ya da render thread'i (PingPongMixin). */
    public static void onPong(long sentMillis) {
        hooked = true;
        long now = Util.getMillis(), rtt = now - sentMillis;
        if (rtt < 0 || rtt > 60_000) return;
        lastRtt = rtt;
        lastAt = now;
    }

    /** ms; bilinmiyorsa -1, tek oyunculuda -2. */
    public static long ping(Minecraft mc) {
        if (mc.getSingleplayerServer() != null && !allowLocal) return -2;
        if (lastRtt >= 0 && Util.getMillis() - lastAt < STALE_MS) return lastRtt;
        ClientPacketListener c = mc.getConnection();
        if (c == null || mc.player == null) return -1;
        PlayerInfo info = c.getPlayerInfo(mc.player.getUUID());
        return info == null ? -1 : info.getLatency();
    }

    static long lastRtt() {
        return lastRtt;
    }
}
