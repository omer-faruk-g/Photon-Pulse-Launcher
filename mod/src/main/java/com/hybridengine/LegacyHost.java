package com.hybridengine;

import com.hybridengine.core.FeatureGate;
import com.hybridengine.core.GlQuery;
import com.hybridengine.core.Host;

import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.client.multiplayer.PlayerInfo;
import net.minecraft.network.chat.Component;

import org.lwjgl.opengl.GL11;

/** v4.0 çekirdeğinin 1.21.7-1.21.8 bağlantısı (kısa komutlar, kart tuşu, Mod FPS Analizi). */
final class LegacyHost implements Host {
    private String gpu;

    @Override
    public long window() {
        return Minecraft.getInstance().getWindow().getWindow();
    }

    @Override
    public boolean screenOpen() {
        return Minecraft.getInstance().screen != null;
    }

    @Override
    public boolean inWorld() {
        return Minecraft.getInstance().player != null;
    }

    @Override
    public void sendCommand(String command) {
        ClientPacketListener c = Minecraft.getInstance().getConnection();
        if (c != null) c.sendCommand(command);
    }

    @Override
    public void notify(String message) {
        Minecraft mc = Minecraft.getInstance();
        if (mc.player != null) mc.player.displayClientMessage(Component.literal(message), true);
    }

    @Override
    public int fps() {
        return Minecraft.getInstance().getFps();
    }

    @Override
    public String gpu() {
        if (gpu == null) {
            String r = GL11.glGetString(GL11.GL_RENDERER);  // render thread (tick), GL bağlamı geçerli
            gpu = r == null ? "" : r;
        }
        return gpu;
    }

    @Override
    public String renderer() {
        return "OpenGL";
    }

    @Override
    public String player() {
        return Minecraft.getInstance().getUser().getName();
    }

    @Override
    public FeatureGate.GlInfo glInfo() {
        return GlQuery.read();  // Features.tick: render thread, GL bağlamı geçerli
    }

    @Override
    public int gfxFeatures() {
        return FeatureGate.F_RENDER_SCALE | FeatureGate.F_CAS | FeatureGate.F_FRAMEGEN | FeatureGate.F_HIZ
                | FeatureGate.F_PLAYER_CULL | FeatureGate.F_ZOOM;
    }

    /** v5.0: OpenGL hattı burada; native kapı reddederse (ör. GL 4.3 yok, yazılım çizici) özellik baştan kapanır. */
    @Override
    public void gfxApplied(int allowed) {
        if ((allowed & FeatureGate.F_FRAMEGEN) == 0 && !SelfTest.SOFT) FrameGen.block();
        if ((allowed & FeatureGate.F_HIZ) == 0) HybridFlags.hiz = false;
    }

    @Override
    public int ping() {
        Minecraft mc = Minecraft.getInstance();
        ClientPacketListener c = mc.getConnection();
        if (c == null || mc.player == null) return -1;
        PlayerInfo info = c.getPlayerInfo(mc.player.getUUID());
        return info == null ? -1 : info.getLatency();
    }
}
