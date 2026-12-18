package com.hybridengine.hud;

import java.io.Reader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Properties;

import com.hybridengine.core.MusicLink;
import com.mojang.blaze3d.platform.InputConstants;

import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientLifecycleEvents;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.rendering.v1.hud.HudElementRegistry;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.sounds.SoundSource;

import org.lwjgl.glfw.GLFW;

/**
 * v7.3 Müzik Merkezi oyun içi parçası (1.21.7-1.21.8): seçilen köşede yarı saydam "Şu an çalıyor" kutusu,
 * Ctrl + ok tuşu kısayolları ve PPL müziği çalarken oyunun kendi müziğini kısma (OptionsMusicMixin).
 * Müzik launcher'da çalar; burada yalnızca 127.0.0.1 UDP köprüsü (MusicLink) ve bir HUD öğesi var. launcher
 * hybridengine.properties'e music.port yazmadıysa hiçbir şey kaydedilmez (sıfır maliyet).
 */
public final class MusicOverlay {
    private static MusicLink link;
    private static boolean[] down = new boolean[5];
    private static float lastFactor = 1f;
    // Kutu metni yalnızca şarkı değişince kurulur (karede tahsis yok).
    private static int textSerial = Integer.MIN_VALUE;
    private static String line1 = "", line2 = "";

    private MusicOverlay() {}

    public static void init(Path propsFile) {
        Properties p = new Properties();
        if (Files.isRegularFile(propsFile)) {
            try (Reader r = Files.newBufferedReader(propsFile)) {
                p.load(r);
            } catch (Exception ignored) {
                return;
            }
        }
        MusicLink l = new MusicLink(p);
        if (!l.enabled()) return;
        link = l;
        ClientTickEvents.END_CLIENT_TICK.register(MusicOverlay::tick);
        if (l.hud != MusicLink.Hud.OFF)
            HudElementRegistry.addLast(ResourceLocation.fromNamespaceAndPath("hybridengine", "music"), MusicOverlay::render);
        ClientLifecycleEvents.CLIENT_STOPPING.register(c -> {
            link.close();
            applyFactor(c, 1f);
        });
    }

    private static void tick(Minecraft mc) {
        long now = System.currentTimeMillis();
        link.tick(now);
        float f = MusicLink.gameMusicFactor;
        if (f != lastFactor) applyFactor(mc, f);
        if (!link.keys || mc.screen != null) {  // sohbet / menü açıkken kısayol yok
            java.util.Arrays.fill(down, false);
            return;
        }
        long w = mc.getWindow().getWindow();
        boolean ctrl = InputConstants.isKeyDown(w, GLFW.GLFW_KEY_LEFT_CONTROL) || InputConstants.isKeyDown(w, GLFW.GLFW_KEY_RIGHT_CONTROL);
        edge(0, ctrl && InputConstants.isKeyDown(w, GLFW.GLFW_KEY_RIGHT), "next");
        edge(1, ctrl && InputConstants.isKeyDown(w, GLFW.GLFW_KEY_LEFT), "prev");
        edge(2, ctrl && InputConstants.isKeyDown(w, GLFW.GLFW_KEY_UP), "volup");
        edge(3, ctrl && InputConstants.isKeyDown(w, GLFW.GLFW_KEY_DOWN), "voldown");
        edge(4, ctrl && InputConstants.isKeyDown(w, GLFW.GLFW_KEY_SPACE), "toggle");
    }

    private static void edge(int i, boolean now, String verb) {
        if (now && !down[i]) link.command(verb);
        down[i] = now;
    }

    // Seçenek değeri değişmez (options.txt'e yazılmaz): mixin son sesi çarpar, burada çalan müzik güncellenir.
    private static void applyFactor(Minecraft mc, float f) {
        lastFactor = f;
        try {
            mc.getSoundManager().updateSourceVolume(SoundSource.MUSIC, mc.options.getSoundSourceVolume(SoundSource.MUSIC));
        } catch (Throwable ignored) {
            // ses sistemi henüz hazır değil: yeni çalan müzik zaten mixin'den geçer
        }
    }

    private static void render(GuiGraphics g, DeltaTracker delta) {
        Minecraft mc = Minecraft.getInstance();
        long now = System.currentTimeMillis();
        if (mc.options.hideGui || mc.getDebugOverlay().showDebugScreen() || !link.visible(now)) return;
        MusicLink.Now n = link.now();
        if (n.serial() != textSerial) {
            textSerial = n.serial();
            line1 = MusicLink.clip(n.title(), 48);
            String src = n.source().isEmpty() ? "" : n.source();
            line2 = MusicLink.clip(n.artist().isEmpty() ? src : n.artist() + "  |  " + src, 56);
        }
        float a = link.alpha(now);
        if (a <= 0f) return;
        var font = mc.font;
        int w = Math.max(font.width(line1), font.width(line2)) + 26, h = 28;
        int x = link.corner.endsWith("l") ? 4 : g.guiWidth() - w - 4;
        int y = link.corner.startsWith("t") ? (link.corner.equals("tl") ? 34 : 4) : g.guiHeight() - h - 40;  // sol üstte FPS satırları
        int bg = ((int) (0x99 * a) << 24) | 0x101418, accent = ((int) (0xFF * a) << 24) | 0x2DD4BF;
        int t1 = ((int) (0xFF * a) << 24) | 0xFFFFFF, t2 = ((int) (0xFF * a) << 24) | 0xA0A8B0;
        g.fill(x, y, x + w, y + h, bg);
        g.fill(x, y, x + 2, y + h, accent);  // sol vurgu çizgisi
        g.drawString(font, n.playing() ? "\u266B" : "||", x + 7, y + 4, accent, false);
        g.drawString(font, line1, x + 18, y + 5, t1, false);
        g.drawString(font, line2, x + 18, y + 16, t2, false);
    }
}
