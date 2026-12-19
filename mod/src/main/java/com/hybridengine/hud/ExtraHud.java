package com.hybridengine.hud;

import java.nio.file.Path;
import java.util.Collection;

import com.hybridengine.HybridEngineClient;
import com.hybridengine.core.HudLayout;

import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.keybinding.v1.KeyBindingHelper;
import net.fabricmc.fabric.api.client.rendering.v1.hud.HudElementRegistry;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.KeyMapping;
import net.minecraft.client.Minecraft;
import net.minecraft.client.Options;
import net.minecraft.client.gui.Font;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.world.effect.MobEffectInstance;
import net.minecraft.world.entity.EquipmentSlot;
import net.minecraft.world.item.ItemStack;

import org.lwjgl.glfw.GLFW;

/**
 * v7.4 genişletilmiş HUD (1.21.7-1.21.8 tam adaptör): koordinat, yön, saat, oyun günü, hız, RAM metin modülleri ve
 * zırh durumu, iksir süreleri, tuş göstergesi (keystrokes) grafik modülleri. Her modül ayrı kutudur; sağ Shift
 * (launcher'dan değiştirilebilir) ile açılan düzenleyicide sürüklenip boyutlandırılır, konumlar
 * hybridengine.properties'e yazılır. Kapalı modül hiç çizilmez; metinler 4 Hz'de yenilenir.
 */
public final class ExtraHud {
    private ExtraHud() {}

    private static final long PERIOD_NS = 250_000_000L;
    private static final int WHITE = 0xFFFFFFFF;
    private static HudLayout layout;
    /** Ana blok modülü (her karede listede aranmasın) ve açık ek modül var mı (açık/kapalı yalnızca açılışta okunur). */
    private static HudLayout.Module main;
    private static boolean anyExtra;
    private static Path cfgFile;
    private static long nextNs;
    private static final HudLayout.Speedometer speedo = new HudLayout.Speedometer();
    /** Metin modülü id'si -> son metin (TEXT sırasıyla). */
    private static final String[] text = new String[HudLayout.TEXT.length];
    /** Düzenleyici için: modül id'si -> son çizilen kutu {x, y, w, h} (ölçek dahil). */
    static final java.util.Map<String, int[]> bounds = new java.util.HashMap<>();
    static volatile boolean editing;

    public static void init(HudLayout l, Path cfg) {
        layout = l;
        main = l.get(HudLayout.MAIN);
        anyExtra = l.anyExtra();
        cfgFile = cfg;
        int key = l.editKey >= 0 ? l.editKey : GLFW.GLFW_KEY_RIGHT_SHIFT;
        KeyMapping edit = KeyBindingHelper.registerKeyBinding(new KeyMapping("key.hybridengine.hudEdit", key, "key.categories.hybridengine"));
        ClientTickEvents.END_CLIENT_TICK.register(mc -> {
            while (edit.consumeClick())
                if (mc.screen == null && mc.player != null) mc.setScreen(new HudEditorScreen(layout, cfgFile));
        });
        HudElementRegistry.addLast(ResourceLocation.fromNamespaceAndPath("hybridengine", "extra"), ExtraHud::render);
    }

    public static HudLayout layout() {
        return layout;
    }

    /** Ana blok (FPS/CPS/Ping satırları) için sol üst köşe; HybridEngineClient.renderHud çağırır. */
    public static int mainX(int screenW) {
        HudLayout.Module m = main;
        if (m == null || !m.placed()) return 4;  // varsayılan konum: karede arama/tahsis yok
        int[] b = bounds.get(HudLayout.MAIN);
        return HudLayout.toPx(m.x, screenW, b == null ? 100 : b[2]);
    }

    public static int mainY(int screenH) {
        HudLayout.Module m = main;
        if (m == null || !m.placed()) return 4;
        int[] b = bounds.get(HudLayout.MAIN);
        return HudLayout.toPx(m.y, screenH, b == null ? 10 : b[3]);
    }

    private static void render(GuiGraphics g, DeltaTracker delta) {
        Minecraft mc = Minecraft.getInstance();
        if (layout == null || mc.player == null) return;
        // Hiçbir ek modül açık değilse, ana blok taşınmamışsa ve düzenleyici kapalıysa bu öğe karede hiç iş yapmaz
        // (FPS kapısı: varsayılan ayarlarla 7.3.0'a göre sıfır ek maliyet).
        if (!editing && !anyExtra && !main.placed()) return;
        if (mc.getDebugOverlay().showDebugScreen() && !editing) return;
        long now = System.nanoTime();
        if (now - nextNs >= 0) {
            nextNs = now + PERIOD_NS;
            refresh(mc, now);
        }
        int sw = g.guiWidth(), sh = g.guiHeight();
        Font font = mc.font;
        // ana blok kutusu (düzenleyicide taşınabilsin): HybridEngineClient + PvpHud satırları
        int mx = mainX(sw), my = mainY(sh);
        int mainH = Math.max(10, HybridEngineClient.hudNextY - my + PvpHud.lineCount() * 10);
        bounds.put(HudLayout.MAIN, new int[] {mx, my, 110, mainH});
        int autoY = HybridEngineClient.hudNextY + PvpHud.lineCount() * 10;  // otomatik modüller ana bloğun altına
        if (main.placed()) autoY = 4;
        for (int i = 0; i < HudLayout.TEXT.length; i++) {
            HudLayout.Module m = layout.get(HudLayout.TEXT[i]);
            String t = text[i];
            if (!m.on || t == null || t.isEmpty()) {
                bounds.remove(HudLayout.TEXT[i]);
                continue;
            }
            int w = font.width(t) + 2, h = 10;
            autoY = draw(g, m, sw, sh, w, h, autoY, (x, y) -> g.drawString(font, t, x, y, WHITE, true));
        }
        LocalPlayer p = mc.player;
        HudLayout.Module armor = layout.get("armor"), pot = layout.get("potions"), keys = layout.get("keys");
        if (armor.on) autoY = draw(g, armor, sw, sh, 46, 5 * 17, autoY, (x, y) -> armor(g, font, p, x, y));
        if (pot.on) {
            Collection<MobEffectInstance> fx = p.getActiveEffects();
            int n = fx.isEmpty() && editing ? 1 : fx.size();
            if (n > 0) {
                int w = 0;
                for (MobEffectInstance e : fx) w = Math.max(w, font.width(effectLine(e)));
                if (fx.isEmpty()) w = font.width("Hız II 1:30");
                autoY = draw(g, pot, sw, sh, w + 2, n * 10, autoY, (x, y) -> potions(g, font, fx, x, y));
            } else bounds.remove("potions");
        }
        if (keys.on) autoY = draw(g, keys, sw, sh, 3 * 22 - 2, 3 * 22 + 14, autoY, (x, y) -> keys(g, font, mc.options, x, y));
    }

    private interface Body {
        void at(int x, int y);
    }

    /** Modülü konumuna (ya da otomatik sütuna) ölçekli çizer; dönüş: sıradaki otomatik y. */
    private static int draw(GuiGraphics g, HudLayout.Module m, int sw, int sh, int w, int h, int autoY, Body body) {
        float s = m.scale;
        int bw = Math.round(w * s), bh = Math.round(h * s);
        int x, y;
        if (m.placed()) {
            x = HudLayout.toPx(m.x, sw, bw);
            y = HudLayout.toPx(m.y, sh, bh);
        } else {
            x = 4;
            y = autoY;
            autoY += bh + 2;
        }
        bounds.put(m.id, new int[] {x, y, bw, bh});
        if (s == 1f) {
            body.at(x, y);
        } else {
            g.pose().pushMatrix();
            g.pose().translate(x, y);
            g.pose().scale(s, s);
            body.at(0, 0);
            g.pose().popMatrix();
        }
        return autoY;
    }

    private static void refresh(Minecraft mc, long now) {
        LocalPlayer p = mc.player;
        for (int i = 0; i < HudLayout.TEXT.length; i++) {
            if (!layout.get(HudLayout.TEXT[i]).on) continue;
            text[i] = switch (HudLayout.TEXT[i]) {
                case "coords" -> HudLayout.coords(p.getX(), p.getY(), p.getZ());
                case "dir" -> HudLayout.facing(p.getYRot());
                case "clock" -> {
                    java.time.LocalTime t = java.time.LocalTime.now();
                    yield HudLayout.clock(t.getHour(), t.getMinute());
                }
                case "day" -> mc.level == null ? "" : HudLayout.day(mc.level.getDayTime());
                case "speed" -> HudLayout.speed(speedo.sample(p.getX(), p.getZ(), now));
                case "mem" -> {
                    Runtime r = Runtime.getRuntime();
                    yield HudLayout.mem(r.totalMemory() - r.freeMemory(), r.maxMemory());
                }
                default -> "";
            };
        }
    }

    private static final EquipmentSlot[] ARMOR = {EquipmentSlot.HEAD, EquipmentSlot.CHEST, EquipmentSlot.LEGS, EquipmentSlot.FEET, EquipmentSlot.MAINHAND};

    private static void armor(GuiGraphics g, Font font, LocalPlayer p, int x, int y) {
        for (EquipmentSlot slot : ARMOR) {
            ItemStack st = p.getItemBySlot(slot);
            if (!st.isEmpty()) {
                g.renderItem(st, x, y);
                g.renderItemDecorations(font, st, x, y);
                int pct = st.isDamageableItem() ? HudLayout.durabilityPct(st.getDamageValue(), st.getMaxDamage()) : -1;
                String t = pct >= 0 ? pct + "%" : st.getCount() > 1 ? Integer.toString(st.getCount()) : "";
                if (!t.isEmpty()) g.drawString(font, t, x + 18, y + 4, HudLayout.durabilityColor(pct), true);
            } else if (editing) {
                g.fill(x + 1, y + 1, x + 15, y + 15, 0x40FFFFFF);
            }
            y += 17;
        }
    }

    private static final String[] ROMAN = {"", "", " II", " III", " IV", " V", " VI", " VII", " VIII", " IX", " X"};

    private static String effectLine(MobEffectInstance e) {
        int a = e.getAmplifier() + 1;
        String name = e.getEffect().value().getDisplayName().getString();
        String lvl = a < ROMAN.length ? ROMAN[a] : " " + a;
        return name + lvl + " " + (e.isInfiniteDuration() ? "**:**" : HudLayout.duration(e.getDuration()));
    }

    private static void potions(GuiGraphics g, Font font, Collection<MobEffectInstance> fx, int x, int y) {
        if (fx.isEmpty()) {
            g.drawString(font, "Hız II 1:30", x, y, 0xFFAAAAAA, true);
            return;
        }
        for (MobEffectInstance e : fx) {
            int c = e.getEffect().value().getColor() | 0xFF000000;
            boolean ending = !e.isInfiniteDuration() && e.getDuration() < 200;  // son 10 sn: yanıp söner
            if (!ending || (System.currentTimeMillis() / 400 & 1) == 0) g.drawString(font, effectLine(e), x, y, c, true);
            y += 10;
        }
    }

    private static void key(GuiGraphics g, Font font, String label, boolean down, int x, int y, int w, int h) {
        g.fill(x, y, x + w, y + h, down ? 0xC0FFFFFF : 0x80000000);
        int tw = font.width(label);
        g.drawString(font, label, x + (w - tw) / 2, y + (h - 8) / 2, down ? 0xFF000000 : WHITE, false);
    }

    private static void keys(GuiGraphics g, Font font, Options o, int x, int y) {
        final int s = 20, gap = 2;
        key(g, font, "W", o.keyUp.isDown(), x + s + gap, y, s, s);
        key(g, font, "A", o.keyLeft.isDown(), x, y + s + gap, s, s);
        key(g, font, "S", o.keyDown.isDown(), x + s + gap, y + s + gap, s, s);
        key(g, font, "D", o.keyRight.isDown(), x + 2 * (s + gap), y + s + gap, s, s);
        int half = (3 * s + 2 * gap - gap) / 2;
        int ry = y + 2 * (s + gap);
        key(g, font, "LMB " + CpsCounter.left(), o.keyAttack.isDown(), x, ry, half, s);
        key(g, font, "RMB " + CpsCounter.right(), o.keyUse.isDown(), x + half + gap, ry, half, s);
        key(g, font, "Boşluk", o.keyJump.isDown(), x, ry + s + gap, 3 * s + 2 * gap, 12);
    }
}
