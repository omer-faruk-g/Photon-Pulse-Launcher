package com.hybridengine.v1_21_11;

import com.hybridengine.core.EngineCore;
import com.hybridengine.core.FeatureGate;
import com.hybridengine.core.Features;
import com.hybridengine.core.GlQuery;
import com.hybridengine.core.GraphicsBackendDetector;
import com.hybridengine.core.Host;
import com.hybridengine.core.HudLines;
import com.hybridengine.core.Watermark;

import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.rendering.v1.hud.HudElementRegistry;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.client.multiplayer.PlayerInfo;
import net.minecraft.network.chat.Component;
import net.minecraft.resources.Identifier;

import org.lwjgl.opengl.GL11;

/**
 * HybridEngine 1.21.11 adaptörü (son obfuscated sürüm): C++ motoru (OS ayarları), FPS/CPS/ping HUD'u, kısa komutlar,
 * Mod FPS Analizi ve kart tuşu. Mixin yok: yalnızca Fabric API olayları. Çizim özellikleri (render ölçeği, kare
 * üretimi, Hi-Z) bu sürümde yok: 1.21.9 ile değişen varlık çizim durumu için ayrı bir port gerektirir.
 */
public final class Client implements ClientModInitializer, Host {
    private HudLines hud;
    private boolean watermark;
    private String gpu;

    @Override
    public void onInitializeClient() {
        EngineCore.start();
        Features.init(this, true);
        hud = new HudLines(Features.config());
        watermark = Features.config().watermark;
        ClientTickEvents.END_CLIENT_TICK.register(mc -> Features.tick());
        HudElementRegistry.addLast(Identifier.fromNamespaceAndPath("hybridengine", "v4_hud"), (g, delta) -> frame(g));
    }

    private void frame(GuiGraphics g) {
        Features.frame();
        Minecraft mc = Minecraft.getInstance();
        if (watermark) Watermark.draw(g::fill, g.guiHeight());  // 7.6 PPL filigranı: sol alt köşe
        if (!hud.any()) return;
        int n = hud.update(this);
        for (int i = 0; i < n; i++) g.drawString(mc.font, hud.line(i), 4, 4 + i * 10, 0xFFFFFFFF);
    }

    @Override
    public long window() {
        return Minecraft.getInstance().getWindow().handle();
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
        Minecraft.getInstance().gui.setOverlayMessage(Component.literal(message), false);
    }

    @Override
    public int fps() {
        return hud == null ? 0 : hud.fps();
    }

    @Override
    public String gpu() {
        if (GraphicsBackendDetector.vulkanModLoaded()) return "";  // VulkanMod: GL bağlamı yok, GL'e dokunulmaz
        if (gpu == null) {
            String r = GL11.glGetString(GL11.GL_RENDERER);
            gpu = r == null ? "" : r;
        }
        return gpu;
    }

    @Override
    public String renderer() {
        return GraphicsBackendDetector.vulkanModLoaded() ? "Vulkan" : "OpenGL";
    }

    @Override
    public FeatureGate.GlInfo glInfo() {
        return GlQuery.read();  // yalnızca OpenGL'de çağrılır (FeatureGate)
    }

    @Override
    public String player() {
        Minecraft mc = Minecraft.getInstance();
        return mc.player == null ? "" : mc.player.getName().getString();
    }

    @Override
    public int ping() {
        Minecraft mc = Minecraft.getInstance();
        ClientPacketListener c = mc.getConnection();
        if (c == null || mc.player == null) return -1;
        PlayerInfo info = c.getPlayerInfo(mc.player.getUUID());
        return info == null ? -1 : info.getLatency();
    }

    @Override
    public double[] position() {  // v7.4 HUD
        var pl = Minecraft.getInstance().player;
        return pl == null ? null : new double[] {pl.getX(), pl.getY(), pl.getZ()};
    }

    @Override
    public float yaw() {
        var pl = Minecraft.getInstance().player;
        return pl == null ? Float.NaN : pl.getYRot();
    }

    @Override
    public long dayTime() {
        var lv = Minecraft.getInstance().level;
        return lv == null ? -1 : lv.getDayTime();
    }
}
