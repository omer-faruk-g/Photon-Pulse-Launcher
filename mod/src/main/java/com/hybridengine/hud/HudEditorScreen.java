package com.hybridengine.hud;

import java.nio.file.Path;

import com.hybridengine.core.HudLayout;

import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.network.chat.Component;

import org.lwjgl.glfw.GLFW;

/**
 * v7.4 sürükle-bırak HUD düzenleyici. Modüller oyundaki gerçek hâlleriyle çizilir (HUD katmanı ekran açıkken de
 * çalışır); bu ekran yalnızca kutuları, tutma ve yapışma çizgilerini ekler. Sol tık sürükle: taşı, tekerlek: boyut,
 * sağ tık: otomatik konum, R: hepsini sıfırla, Esc: kaydet ve çık. Oyun duraklatılmaz.
 */
final class HudEditorScreen extends Screen {
    private static final String[] NAMES = {
        "main", "FPS / CPS / Ping", "coords", "Koordinat", "dir", "Yön", "clock", "Saat", "day", "Oyun günü", "speed", "Hız",
        "mem", "RAM", "armor", "Zırh", "potions", "İksirler", "keys", "Tuşlar"};
    private final HudLayout layout;
    private final Path cfg;
    private HudLayout.Module drag;
    private int grabX, grabY;
    private boolean dirty;
    private String status = "";

    HudEditorScreen(HudLayout layout, Path cfg) {
        super(Component.literal("HUD düzenleyici"));
        this.layout = layout;
        this.cfg = cfg;
    }

    private static String name(String id) {
        for (int i = 0; i < NAMES.length; i += 2)
            if (NAMES[i].equals(id)) return NAMES[i + 1];
        return id;
    }

    @Override
    protected void init() {
        ExtraHud.editing = true;
    }

    @Override
    public boolean isPauseScreen() {
        return false;
    }

    @Override
    public void renderBackground(GuiGraphics g, int mouseX, int mouseY, float delta) {
        g.fill(0, 0, width, height, 0x30000000);  // dünya görünür kalsın, bulanıklık yok
    }

    @Override
    public void render(GuiGraphics g, int mouseX, int mouseY, float delta) {
        super.render(g, mouseX, mouseY, delta);
        if (drag != null) {  // ekran ortası yapışma kılavuzu
            g.fill(width / 2, 0, width / 2 + 1, height, 0x40FFFFFF);
            g.fill(0, height / 2, width, height / 2 + 1, 0x40FFFFFF);
        }
        HudLayout.Module hover = pick(mouseX, mouseY);
        for (HudLayout.Module m : layout.modules()) {
            int[] b = ExtraHud.bounds.get(m.id);
            if (!m.on || b == null) continue;
            boolean hot = m == hover || m == drag;
            int c = hot ? 0xFFFFDD55 : m.placed() ? 0xA0FFFFFF : 0x6055FFFF;
            outline(g, b[0] - 1, b[1] - 1, b[2] + 2, b[3] + 2, c);
            if (hot) {
                String t = name(m.id) + (m.scale != 1f ? "  " + m.scale + "x" : "") + (m.placed() ? "" : "  (otomatik)");
                int ty = b[1] > 12 ? b[1] - 11 : b[1] + b[3] + 2;
                g.drawString(font, t, b[0], ty, 0xFFFFDD55, true);
            }
        }
        String help = "Sürükle: taşı  |  Tekerlek: boyut  |  Sağ tık: otomatik  |  R: sıfırla  |  Esc: kaydet";
        g.drawCenteredString(font, help, width / 2, height - 34, 0xFFFFFFFF);
        if (!status.isEmpty()) g.drawCenteredString(font, status, width / 2, height - 22, 0xFFAAAAAA);
    }

    private static void outline(GuiGraphics g, int x, int y, int w, int h, int c) {
        g.fill(x, y, x + w, y + 1, c);
        g.fill(x, y + h - 1, x + w, y + h, c);
        g.fill(x, y, x + 1, y + h, c);
        g.fill(x + w - 1, y, x + w, y + h, c);
    }

    /** Fare altındaki modül; üst üste binenlerde en küçük kutu (içteki) kazanır. */
    private HudLayout.Module pick(double mx, double my) {
        HudLayout.Module best = null;
        int bestArea = Integer.MAX_VALUE;
        for (HudLayout.Module m : layout.modules()) {
            int[] b = ExtraHud.bounds.get(m.id);
            if (!m.on || b == null) continue;
            if (mx >= b[0] && mx < b[0] + b[2] && my >= b[1] && my < b[1] + b[3] && b[2] * b[3] < bestArea) {
                best = m;
                bestArea = b[2] * b[3];
            }
        }
        return best;
    }

    @Override
    public boolean mouseClicked(double mx, double my, int button) {
        HudLayout.Module m = pick(mx, my);
        if (m == null) return super.mouseClicked(mx, my, button);
        int[] b = ExtraHud.bounds.get(m.id);
        if (button == GLFW.GLFW_MOUSE_BUTTON_RIGHT) {
            m.x = m.y = Float.NaN;
            dirty = true;
            status = name(m.id) + ": otomatik konum";
            return true;
        }
        if (button == GLFW.GLFW_MOUSE_BUTTON_LEFT) {
            drag = m;
            grabX = (int) mx - b[0];
            grabY = (int) my - b[1];
            return true;
        }
        return false;
    }

    @Override
    public boolean mouseDragged(double mx, double my, int button, double dx, double dy) {
        if (drag == null) return super.mouseDragged(mx, my, button, dx, dy);
        int[] b = ExtraHud.bounds.get(drag.id);
        int w = b == null ? 10 : b[2], h = b == null ? 10 : b[3];
        int x = HudLayout.snap((int) mx - grabX, width, w), y = HudLayout.snap((int) my - grabY, height, h);
        drag.x = HudLayout.toFrac(x, width, w);
        drag.y = HudLayout.toFrac(y, height, h);
        dirty = true;
        return true;
    }

    @Override
    public boolean mouseReleased(double mx, double my, int button) {
        if (drag != null && button == GLFW.GLFW_MOUSE_BUTTON_LEFT) {
            drag = null;
            return true;
        }
        return super.mouseReleased(mx, my, button);
    }

    @Override
    public boolean mouseScrolled(double mx, double my, double sx, double sy) {
        HudLayout.Module m = pick(mx, my);
        if (m == null || sy == 0) return false;
        m.scale = HudLayout.clampScale(m.scale + (sy > 0 ? 0.1f : -0.1f));
        dirty = true;
        status = name(m.id) + ": " + m.scale + "x";
        return true;
    }

    @Override
    public boolean keyPressed(int key, int scan, int mods) {
        if (key == GLFW.GLFW_KEY_R) {
            layout.reset();
            dirty = true;
            status = "Tüm modüller otomatik konumda, 1x";
            return true;
        }
        return super.keyPressed(key, scan, mods);
    }

    @Override
    public void removed() {
        ExtraHud.editing = false;
        if (dirty && !layout.save(cfg) && minecraft != null && minecraft.player != null)
            minecraft.player.displayClientMessage(Component.literal("HUD konumları kaydedilemedi"), true);
        dirty = false;
        super.removed();
    }
}
