package com.hybridengine.v26_4;

import java.lang.reflect.Method;

import com.hybridengine.core.EngineCore;
import com.hybridengine.core.FeatureGate;
import com.hybridengine.core.Features;
import com.hybridengine.core.Host;
import com.hybridengine.core.HudLines;
import com.hybridengine.core.Watermark;

import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.rendering.v1.hud.HudElementRegistry;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.network.chat.Component;
import net.minecraft.resources.Identifier;
import net.minecraft.util.CommonColors;

import com.mojang.blaze3d.platform.InputConstants;
import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.renderpearl.api.device.GpuDevice;

import org.lwjgl.sdl.SDLMouse;

/**
 * HybridEngine 26.4 adaptörü. 26.4'te varsayılan çizici Vulkan; OpenGL yalnızca geçici bir yedek. Bu yüzden:
 * motorun OS ayarları, HUD, kısa komutlar, Mod FPS Analizi ve kart tuşu her iki çizicide çalışır (hiçbiri GL
 * çağırmaz). 26.4 GLFW yerine SDL kullanır: tuş ve fare yoklaması burada yapılır (down). Vulkan
 * seçiliyken çizim modülü güvenli biçimde pasif kalır (launcher bunu kısa bir notla söyler).
 *
 * <p>26.4'te adı doğrulanamayan çağrılar (oyuncu gecikmesi) yansıma ile, bulunamazsa sessizce atlanır.
 */
public final class Client implements ClientModInitializer, Host {
    private HudLines hud;
    private boolean watermark;
    private String gpu, renderer;

    @Override
    public void onInitializeClient() {
        EngineCore.start();
        Features.init(this, true);
        hud = new HudLines(Features.config());
        watermark = Features.config().watermark;
        ClientTickEvents.END_CLIENT_TICK.register(mc -> Features.tick());
        HudElementRegistry.addLast(Identifier.fromNamespaceAndPath("hybridengine", "v4_hud"), this::frame);
    }

    private void frame(GuiGraphicsExtractor g) {
        Features.frame();
        Minecraft mc = Minecraft.getInstance();
        if (watermark) Watermark.draw(g::fill, g.guiHeight());  // 7.6 PPL filigranı: sol alt köşe
        if (!hud.any()) return;
        int n = hud.update(this);
        for (int i = 0; i < n; i++) g.text(mc.font, hud.line(i), 4, 4 + i * 10, CommonColors.WHITE);
    }

    @Override
    public long window() {
        return Minecraft.getInstance().getWindow().handle();
    }

    /** 26.4'te GLFW yok: çekirdeğin GLFW kodları SDL tarama koduna, fare düğmeleri SDL maskesine çevrilir. */
    @Override
    public boolean down(int code) {
        if (code == Integer.MIN_VALUE) return false;
        if (code < 0) {
            int button = code == -2 ? 3 : code == -3 ? 2 : -code;  // SDL: 1 sol, 2 orta, 3 sağ, 4-5 yan
            return (SDLMouse.SDL_GetMouseState(null, null) & 1 << button - 1) != 0;
        }
        int key = scancode(code);
        return key > 0 && InputConstants.isKeyDown(key);
    }

    static int scancode(int glfw) {
        if (glfw >= 'A' && glfw <= 'Z') return InputConstants.KEY_A + glfw - 'A';
        if (glfw == '0') return InputConstants.KEY_0;
        if (glfw >= '1' && glfw <= '9') return InputConstants.KEY_1 + glfw - '1';
        if (glfw >= 290 && glfw <= 301) return InputConstants.KEY_F1 + glfw - 290;
        return switch (glfw) {
            case 340 -> InputConstants.KEY_LSHIFT;
            case 341 -> InputConstants.KEY_LCONTROL;
            case 342 -> InputConstants.KEY_LALT;
            case 344 -> InputConstants.KEY_RSHIFT;
            case 345 -> InputConstants.KEY_RCONTROL;
            case 346 -> InputConstants.KEY_RALT;
            case 258 -> InputConstants.KEY_TAB;
            case 280 -> InputConstants.KEY_CAPSLOCK;
            case 96 -> InputConstants.KEY_GRAVE;
            default -> 0;
        };
    }

    @Override
    public boolean screenOpen() {
        return Minecraft.getInstance().gui.screen() != null;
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

    /** Minecraft'ın kendi aygıt bilgisi: iki çizicide de GL/Vulkan çağrısı yapmadan okunur. */
    @Override
    public String renderer() {
        if (renderer == null) readDevice();
        return renderer == null ? "" : renderer;
    }

    @Override
    public String gpu() {
        if (gpu == null) readDevice();
        return gpu == null ? "" : gpu;
    }

    private void readDevice() {
        GpuDevice d = RenderSystem.tryGetDevice();
        if (d == null) return;  // çizici henüz hazır değil: sonraki çağrıda yeniden denenir
        renderer = d.getDeviceInfo().backendName().contains("Vulkan") ? "Vulkan" : "OpenGL";
        gpu = d.getDeviceInfo().name();
    }

    /**
     * v5.0: 26.4 OpenGL yedeğinde GL'e dokunulmaz (adaptör hiçbir çizicide GL çağırmaz). Minecraft 26.x OpenGL için en az
     * 3.3 ister: oyun açıldıysa bu taban sağlanmıştır.
     */
    @Override
    public FeatureGate.GlInfo glInfo() {
        return new FeatureGate.GlInfo(3, 3, 0, gpu());
    }

    /** v5.0: render ölçeği ve CAS Minecraft'ın ortak çizim API'siyle iki çizicide de çalışır (WorldScale). */
    @Override
    public int gfxFeatures() {
        return FeatureGate.F_RENDER_SCALE | FeatureGate.F_CAS;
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
        return lv == null ? -1 : lv.getOverworldClockTime();  // 26.x: gün zamanı dünya saatlerinde (world clocks)
    }
}
