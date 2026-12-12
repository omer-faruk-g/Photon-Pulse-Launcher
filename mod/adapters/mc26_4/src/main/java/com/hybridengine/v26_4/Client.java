package com.hybridengine.v26_4;

import java.lang.reflect.Method;

import com.hybridengine.core.EngineCore;
import com.hybridengine.core.Features;
import com.hybridengine.core.Host;
import com.hybridengine.core.HudLines;

import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.rendering.v1.hud.HudElementRegistry;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.network.chat.Component;
import net.minecraft.resources.Identifier;
import net.minecraft.util.CommonColors;

import org.lwjgl.glfw.GLFW;

/**
 * HybridEngine 26.4 adaptörü. 26.4'te varsayılan çizici Vulkan; OpenGL yalnızca geçici bir yedek. Bu yüzden:
 * motorun OS ayarları, HUD, kısa komutlar, Mod FPS Analizi ve kart tuşu her iki çizicide çalışır (hiçbiri GL
 * çağırmaz); GL'ye dokunan tek şey GPU adının okunmasıdır ve o da yalnızca OpenGL bağlamı varken yapılır. Vulkan
 * seçiliyken çizim modülü güvenli biçimde pasif kalır (launcher bunu kısa bir notla söyler).
 *
 * <p>26.4'te adı doğrulanamayan çağrılar (oyuncu gecikmesi) yansıma ile, bulunamazsa sessizce atlanır.
 */
public final class Client implements ClientModInitializer, Host {
    private HudLines hud;
    private String gpu, renderer;

    @Override
    public void onInitializeClient() {
        EngineCore.start();
        Features.init(this, true);
        hud = new HudLines(Features.config());
        ClientTickEvents.END_CLIENT_TICK.register(mc -> Features.tick());
        HudElementRegistry.addLast(Identifier.fromNamespaceAndPath("hybridengine", "v4_hud"), this::frame);
    }

    private void frame(GuiGraphicsExtractor g) {
        Features.frame();
        if (!hud.any()) return;
        Minecraft mc = Minecraft.getInstance();
        int n = hud.update(this);
        for (int i = 0; i < n; i++) g.text(mc.font, hud.line(i), 4, 4 + i * 10, CommonColors.WHITE);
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
        Minecraft.getInstance().gui.hud.setOverlayMessage(Component.literal(message), false);
    }

    @Override
    public int fps() {
        return hud == null ? 0 : hud.fps();
    }

    /** Çizim iş parçacığında çağrılır (kart tuşu, analiz raporu): GL bağlamı varsa OpenGL'dir. */
    @Override
    public String renderer() {
        if (renderer == null) renderer = GLFW.glfwGetCurrentContext() != 0L ? "OpenGL" : "Vulkan";
        return renderer;
    }

    @Override
    public String gpu() {
        if (gpu != null) return gpu;
        gpu = "";
        if (!"OpenGL".equals(renderer())) return gpu;
        try {
            Class<?> gl = Class.forName("org.lwjgl.opengl.GL11");
            Object r = gl.getMethod("glGetString", int.class).invoke(null, 0x1F01); // GL_RENDERER
            if (r != null) gpu = r.toString();
        } catch (ReflectiveOperationException | LinkageError ignored) {
            // GL yoksa GPU adı boş kalır
        }
        return gpu;
    }

    @Override
    public String player() {
        Minecraft mc = Minecraft.getInstance();
        return mc.player == null ? "" : mc.player.getName().getString();
    }

    private static Method latency;
    private static boolean latencyMissing;

    @Override
    public int ping() {
        Minecraft mc = Minecraft.getInstance();
        ClientPacketListener c = mc.getConnection();
        if (c == null || mc.player == null || latencyMissing) return -1;
        try {
            Object info = c.getClass().getMethod("getPlayerInfo", java.util.UUID.class).invoke(c, mc.player.getUUID());
            if (info == null) return -1;
            if (latency == null) latency = info.getClass().getMethod("getLatency");
            return (Integer) latency.invoke(info);
        } catch (ReflectiveOperationException | ClassCastException e) {
            latencyMissing = true;
            return -1;
        }
    }
}
