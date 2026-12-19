package com.hybridengine.lite;

import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.lang.reflect.Proxy;
import java.util.UUID;

import com.hybridengine.core.Adapters;
import com.hybridengine.core.Log;
import com.hybridengine.core.EngineCore;
import com.hybridengine.core.Features;
import com.hybridengine.core.Host;
import com.hybridengine.core.HudLines;
import com.hybridengine.core.Watermark;

import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.loader.api.FabricLoader;
import net.fabricmc.loader.api.MappingResolver;

/**
 * HybridEngine Lite: kendi adaptörü olmayan her Minecraft sürümü (Fabric 1.14 - 1.21.x, 26.x, Legacy Fabric 1.3.2 -
 * 1.13.2). Derleme zamanında hiçbir Minecraft sınıfına bağlı değildir; oyun üyelerine LiteNames ile yansıma üzerinden,
 * Fabric API / Legacy Fabric API olaylarına Proxy ile bağlanır.
 *
 * Sunulan: C++ motoru (işletim sistemi ayarları), FPS/CPS/ping HUD'u, kısa komutlar (1.14+), Mod FPS Analizi, kart tuşu.
 * Sunulmayan: çizim özellikleri (render ölçeği, kare üretimi, Hi-Z, oyuncu LOD) yalnızca tam adaptörlerde
 * (1.21.4, 1.21.7-1.21.8, 1.21.11, 26.4). Bir üye bulunamazsa yalnızca o özellik kapanır.
 */
public final class LiteClient implements ClientModInitializer, Host {
    static final int WHITE = 0xFFFFFFFF;
    private static final Log LOG = Log.get("HybridEngine");

    private LiteNames names;
    private boolean legacy;
    private HudLines hud;
    /** 7.6 PPL filigranı (Lite ölçeksiz çizer: sürümlerin matris API'si farklı). */
    private boolean watermark;
    private Object mcCache;
    private boolean tickEvent;
    private long lastTickNs;
    private String toast = "";
    private long toastUntil;
    private String gpu;
    private boolean warnedCmd;

    @Override
    public void onInitializeClient() {
        String ns = Adapters.liteNamespace();
        legacy = ns.startsWith("l:");
        names = new LiteNames(ns, legacy ? officialMapper() : LiteNames.IDENTITY, LiteClient.class.getClassLoader());
        EngineCore.start();
        Features.init(this, true);
        hud = new HudLines(Features.config());
        watermark = Features.config().watermark;
        tickEvent = register("net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents", "END_CLIENT_TICK",
                "net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents$EndTick", false)
                || register("net.fabricmc.fabric.api.event.client.ClientTickCallback", "EVENT",
                        "net.fabricmc.fabric.api.event.client.ClientTickCallback", false);
        boolean hudEvent = register("net.fabricmc.fabric.api.client.rendering.v1.HudRenderCallback", "EVENT",
                "net.fabricmc.fabric.api.client.rendering.v1.HudRenderCallback", true)
                || register("net.legacyfabric.fabric.api.client.rendering.v1.HudRenderCallback", "EVENT",
                        "net.legacyfabric.fabric.api.client.rendering.v1.HudRenderCallback", true)
                || registerHudElement();
        LOG.info("HybridEngine Lite | Minecraft {} | adlar {} ({}) | tick {} | HUD {}", Adapters.minecraft(), ns,
                names.any() ? "tabloda" : "tabloda yok: yalnizca motor + analiz", tickEvent ? "olay" : "HUD'dan",
                hudEvent ? "acik" : "yok (bu surumde HUD olayi yok)");
    }

    /** Legacy Fabric: resmi (official) adlar -> çalışma adları (Fabric Loader'ın eşleme ağacı). */
    private static LiteNames.Mapper officialMapper() {
        MappingResolver r = FabricLoader.getInstance().getMappingResolver();
        return new LiteNames.Mapper() {
            @Override
            public String cls(String dotted) {
                return r.mapClassName("official", dotted);
            }

            @Override
            public String field(String owner, String name, String desc) {
                return r.mapFieldName("official", owner, name, desc);
            }

            @Override
            public String method(String owner, String name, String desc) {
                return r.mapMethodName("official", owner, name, desc);
            }
        };
    }

    /** Fabric / Legacy Fabric olayına Proxy dinleyici kaydeder. Sınıf yoksa false (o sürümde bu olay yok). */
    private boolean register(String holder, String field, String listener, boolean hudCall) {
        try {
            ClassLoader l = LiteClient.class.getClassLoader();
            Object event = Class.forName(holder, true, l).getField(field).get(null);
            Class<?> type = Class.forName(listener, false, l);
            InvocationHandler h = (proxy, m, args) -> {
                if (m.getDeclaringClass() == Object.class) {
                    return switch (m.getName()) {
                        case "equals" -> proxy == args[0];
                        case "hashCode" -> System.identityHashCode(proxy);
                        default -> "HybridEngineLite@" + listener;
                    };
                }
                try {
                    if (hudCall) frame(args);
                    else tick();
                } catch (Throwable t) {  // dinleyici hatası oyunu çökertmesin
                    LOG.debug("HybridEngine Lite dinleyici hatasi", t);
                }
                return m.getReturnType() == boolean.class ? Boolean.FALSE : null;
            };
            Object p = Proxy.newProxyInstance(l, new Class<?>[] {type}, h);
            publicRegister(event).invoke(event, p);
            return true;
        } catch (Throwable t) {
            return false;
        }
    }

    /** 26.x: HudRenderCallback kaldırıldı; Fabric API HudElementRegistry.addLast(Identifier, HudElement). */
    private boolean registerHudElement() {
        try {
            ClassLoader l = LiteClient.class.getClassLoader();
            Class<?> reg = Class.forName("net.fabricmc.fabric.api.client.rendering.v1.hud.HudElementRegistry", true, l);
            Class<?> type = Class.forName("net.fabricmc.fabric.api.client.rendering.v1.hud.HudElement", false, l);
            Object id = names.call("id.of", null, "hybridengine", "lite_hud");
            if (id == null) return false;
            InvocationHandler h = (proxy, m, args) -> {
                if (m.getDeclaringClass() == Object.class) {
                    return switch (m.getName()) {
                        case "equals" -> proxy == args[0];
                        case "hashCode" -> System.identityHashCode(proxy);
                        default -> "HybridEngineLite@HudElement";
                    };
                }
                try {
                    frame(args);
                } catch (Throwable t) {
                    LOG.debug("HybridEngine Lite dinleyici hatasi", t);
                }
                return null;
            };
            Object p = Proxy.newProxyInstance(l, new Class<?>[] {type}, h);
            for (Method m : reg.getMethods())
                if (m.getName().equals("addLast") && m.getParameterCount() == 2 && m.getParameterTypes()[0].isInstance(id)) {
                    m.invoke(null, id, p);
                    return true;
                }
            return false;
        } catch (Throwable t) {
            return false;
        }
    }

    /** Event.register(T): olayın gerçek sınıfı paket-özel olabilir; yöntemi açık (public) üst sınıftan al. */
    private static Method publicRegister(Object event) throws NoSuchMethodException {
        for (Class<?> c = event.getClass(); c != null; c = c.getSuperclass())
            if (Modifier.isPublic(c.getModifiers()))
                for (Method m : c.getMethods())
                    if (m.getName().equals("register") && m.getParameterCount() == 1) return m;
        throw new NoSuchMethodException("register");
    }

    private void tick() {
        lastTickNs = System.nanoTime();
        Features.tick();
    }

    private void frame(Object[] args) {
        Object ctx = args != null && args.length > 0 ? args[0] : null;
        if (legacy && ctx != null && mcCache == null) mcCache = ctx;  // Legacy HudRenderCallback(MinecraftClient, float)
        if (!tickEvent && System.nanoTime() - lastTickNs >= 50_000_000L) tick();  // tick olayı yoksa ~20 Hz
        Features.frame();
        if (watermark) watermark(ctx);
        if (debugShown()) return;
        int n = hud.any() ? hud.update(this) : 0;
        int y = 4;
        for (int i = 0; i < n; i++, y += 10) draw(ctx, hud.line(i), 4, y);
        if (!toast.isEmpty() && System.currentTimeMillis() < toastUntil) draw(ctx, toast, 4, y);
    }

    /** Sol alt köşe "PPL": 1.20+ ve 26.x'te noktalı dolgu (core.Watermark), daha eskide yazı tipiyle. GUI yüksekliği
     *  tabloda yoksa (Legacy) çizilmez. */
    private void watermark(Object ctx) {
        Object w = names.call("mc.window", mc());
        if (w == null) w = names.get("mc.window", mc());
        Object h = w == null ? null : names.call("win.gh", w);
        if (!(h instanceof Integer gh) || gh <= 0) return;
        Method fill = names.method("fill");
        if (fill != null && fill.getDeclaringClass().isInstance(ctx)) {
            Watermark.draw((x1, y1, x2, y2, c) -> {
                try {
                    fill.invoke(ctx, x1, y1, x2, y2, c);
                } catch (Throwable ignored) {
                    // bir karelik çizim hatası önemsiz
                }
            }, gh);
        } else {
            draw(ctx, Watermark.TEXT, Watermark.x(), gh - Watermark.MARGIN - 9, Watermark.COLOR);
        }
    }

    private boolean debugShown() {
        Object dbg = names.call("mc.debugHud", mc());
        if (dbg != null) return Boolean.TRUE.equals(names.call("dbg.shown", dbg));
        Object opt = names.get("mc.options", mc());
        return opt != null && Boolean.TRUE.equals(names.get("opt.debug", opt));
    }

    /** Sürümün metin çizim yöntemiyle tek satır: DrawContext (1.20+), MatrixStack (1.16-1.19) ya da düz (1.15, Legacy). */
    private void draw(Object ctx, String text, int x, int y) {
        draw(ctx, text, x, y, WHITE);
    }

    private void draw(Object ctx, String text, int x, int y, int color) {
        Method m = names.method("draw");
        Object font = names.get("mc.font", mc());
        if (m == null || font == null) return;
        Object target = m.getDeclaringClass().isInstance(ctx) ? ctx : font;
        Class<?>[] p = m.getParameterTypes();
        Object[] a = new Object[p.length];
        int num = 0;
        for (int i = 0; i < p.length; i++) {
            Class<?> t = p[i];
            if (t == String.class) a[i] = text;
            else if (t == boolean.class) a[i] = Boolean.TRUE;  // gölgeli
            else if (t == int.class || t == float.class) {
                int v = num == 0 ? x : num == 1 ? y : color;
                num++;
                a[i] = t == int.class ? (Object) v : (Object) (float) v;
            } else if (t.isInstance(font)) a[i] = font;
            else if (t.isInstance(ctx)) a[i] = ctx;  // MatrixStack
            else return;  // gereken bağlam yok: çizme
        }
        try {
            m.invoke(target, a);
        } catch (Throwable ignored) {
            // bir karelik çizim hatası önemsiz
        }
    }

    private Object mc() {
        if (mcCache == null) {
            Object o = legacy ? names.get("mc.instance", null) : names.call("mc.get", null);
            mcCache = o;
        }
        return mcCache;
    }

    @Override
    public long window() {
        if (legacy) return 0;  // LWJGL 2: GLFW penceresi yok (down() LWJGL 2 ile yoklar)
        Object mc = mc();
        Object w = names.call("mc.window", mc);
        if (w == null) w = names.get("mc.window", mc);
        Object h = w == null ? null : names.call("win.handle", w);
        return h instanceof Long l ? l : 0;
    }

    @Override
    public boolean down(int code) {
        if (legacy) return LiteKeys.down(code);
        return Host.super.down(code);
    }

    @Override
    public boolean screenOpen() {
        Object mc = mc();
        if (names.get("mc.screen", mc) != null) return true;
        Object gui = names.has("gui.screen") ? names.get("mc.gui", mc) : null;  // 26.2+: ekran Gui'de
        return gui != null && names.call("gui.screen", gui) != null;
    }

    @Override
    public boolean inWorld() {
        return names.get("mc.player", mc()) != null;
    }

    @Override
    public void sendCommand(String command) {
        Object mc = mc(), player = names.get("mc.player", mc), net = names.call("mc.net", mc);
        Method m = names.method("cmd");
        if (m != null) {
            Object target = m.getDeclaringClass().isInstance(net) ? net : player;
            if (target == null) return;
            Object[] a = m.getParameterCount() == 2 ? new Object[] {command, null} : new Object[] {command};
            if (names.call("cmd", target, a) != null || m.getReturnType() == void.class) return;
        }
        if (names.has("chat") && player != null) {
            names.call("chat", player, "/" + command);
            return;
        }
        if (!warnedCmd) {
            warnedCmd = true;
            LOG.warn("HybridEngine Lite: bu surumde kisa komut gonderilemiyor ({})", Adapters.minecraft());
        }
    }

    @Override
    public void notify(String message) {
        Object hudObj = names.get("mc.hud", mc());
        Object inner = hudObj != null && names.has("gui.hud") ? names.get("gui.hud", hudObj) : null;
        if (inner != null) hudObj = inner;  // 26.2+: eylem çubuğu Gui.hud'da
        Object text = names.call("text.literal", null, message);
        if (hudObj != null && text != null && names.has("hud.overlay")) {
            names.call("hud.overlay", hudObj, text, false);
            return;
        }
        toast = message;  // eylem çubuğu yok: HUD'un altında 3 sn
        toastUntil = System.currentTimeMillis() + 3000;
    }

    @Override
    public int fps() {
        return hud == null ? 0 : hud.fps();
    }

    @Override
    public String gpu() {
        if (gpu == null) {
            try {  // LWJGL 2 ve 3'te aynı sınıf ve yöntem
                Class<?> gl = Class.forName("org.lwjgl.opengl.GL11", true, LiteClient.class.getClassLoader());
                Object r = gl.getMethod("glGetString", int.class).invoke(null, 0x1F01);  // GL_RENDERER
                gpu = r == null ? "" : r.toString();
            } catch (Throwable t) {
                gpu = "";
            }
        }
        return gpu;
    }

    @Override
    public String renderer() {
        return "OpenGL";
    }

    @Override
    public String player() {
        Object p = names.get("mc.player", mc());
        Object n = p == null ? null : names.call("ent.name", p);
        Object s = n == null ? null : names.call("text.string", n);
        return s == null ? "" : s.toString();
    }

    @Override
    public int ping() {
        Object mc = mc(), p = names.get("mc.player", mc), net = names.call("mc.net", mc);
        if (p == null || net == null) return -1;
        Object id = names.call("ent.uuid", p);
        Object e = id instanceof UUID ? names.call("net.entry", net, id) : null;
        Object l = e == null ? null : names.call("entry.latency", e);
        return l instanceof Integer i ? i : -1;
    }

    @Override
    public double[] position() {  // v7.4 HUD (tabloda yoksa satır çizilmez)
        Object p = names.get("mc.player", mc());
        if (p == null) return null;
        Object x = names.value("ent.x", p), y = names.value("ent.y", p), z = names.value("ent.z", p);
        if (!(x instanceof Double dx) || !(y instanceof Double dy) || !(z instanceof Double dz)) return null;
        return new double[] {dx, dy, dz};
    }

    @Override
    public float yaw() {
        Object p = names.get("mc.player", mc());
        Object v = p == null ? null : names.value("ent.yaw", p);
        return v instanceof Float f ? f : Float.NaN;
    }

    @Override
    public long dayTime() {
        Object w = names.get("mc.world", mc());
        Object v = w == null ? null : names.value("world.time", w);
        return v instanceof Long l ? l : -1;
    }

    /** Test: tabloyu dışarıdan vermek için. */
    void init(LiteNames n, boolean isLegacy, Object mc, HudLines lines) {
        names = n;
        legacy = isLegacy;
        mcCache = mc;
        hud = lines;
        watermark = true;
    }

    void frameForTest(Object[] args) {
        frame(args);
    }
}
