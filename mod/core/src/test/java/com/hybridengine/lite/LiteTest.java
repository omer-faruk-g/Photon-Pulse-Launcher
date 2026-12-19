package com.hybridengine.lite;

import java.util.List;
import java.util.Map;

import com.hybridengine.core.CoreConfig;
import com.hybridengine.core.HudLines;

import net.minecraft.FakeMc;

/** Lite: ad tablosu + yansıma (sahte intermediary ve Legacy sınıfları). CoreTest çağırır. */
public final class LiteTest {
    private static int fail;

    private LiteTest() {}

    private static void check(boolean ok, String what) {
        System.out.println((ok ? "OK   " : "HATA ") + what);
        if (!ok) fail++;
    }

    public static int run(CoreConfig cfg) throws Exception {
        List<LiteNames.Row> all = LiteNames.load();
        check(all.size() > 100 && all.stream().anyMatch(r -> r.ns().equals("l:1.8.9")) && all.stream().anyMatch(r -> r.ns().equals("o")),
                "Lite tablosu okundu (" + all.size() + " satir)");
        for (String v : new String[] {"1.3.2", "1.6.4", "1.7.10", "1.8.9", "1.12.2", "1.13.2"})
            check(all.stream().filter(r -> r.ns().equals("l:" + v)).count() == 8, "Legacy " + v + ": 8 uye");

        ClassLoader cl = LiteTest.class.getClassLoader();
        LiteNames n = new LiteNames(all, "i", LiteNames.IDENTITY, cl);
        check(n.has("mc.get") && n.has("mc.window") && n.has("win.handle") && n.has("draw") && n.has("cmd") && n.has("ent.uuid")
                && n.has("ent.name") && n.has("text.literal") && n.has("dbg.shown"), "intermediary uyeleri cozuldu (kalitim + arayuz dahil)");
        check(!n.has("opt.debug") && !n.has("chat.yok"), "olmayan uye: yok sayilir");
        check(n.method("draw").getDeclaringClass().getName().equals("net.minecraft.class_332"), "1.20+ cizim: DrawContext.drawText");

        LiteClient c = new LiteClient();
        HudLines hud = new HudLines(cfg);
        c.init(n, false, null, hud);
        check(c.window() == 77L && c.inWorld() && !c.screenOpen(), "pencere, dunya, ekran");
        check(c.player().equals("Steve") && c.ping() == 42, "oyuncu adi ve ping");
        FakeMc.LOG.clear();
        c.sendCommand("hub");
        c.notify("merhaba");
        Object ctx = Class.forName("net.minecraft.class_332", true, cl).getDeclaredConstructor();
        java.lang.reflect.Constructor<?> k = (java.lang.reflect.Constructor<?>) ctx;
        k.setAccessible(true);
        c.frameForTest(new Object[] {k.newInstance(), 1f});
        check(FakeMc.LOG.contains("komut hub") && FakeMc.LOG.contains("eylem merhaba"), "komut ve eylem cubugu: " + FakeMc.LOG);
        check(FakeMc.LOG.stream().anyMatch(s -> s.startsWith("ciz FPS") && s.endsWith("4,4 ffffffff true")), "HUD satiri DrawContext ile");
        check(FakeMc.LOG.stream().filter(s -> s.startsWith("doldur ")).count() == 11 && FakeMc.LOG.contains("doldur 2,232-5,233 d0ffffff")
                && FakeMc.LOG.contains("doldur 1,231-14,238 50000000"), "7.6: PPL filigrani sol altta noktali dolgu (GUI yuksekligi 240): " + FakeMc.LOG);

        // Legacy 1.8.9: tablo resmi adları ("ave", "S", "k"...) test eşleyicisiyle sahte sınıfa çevrilir.
        Map<String, String> cls = Map.of("ave", "lfake.LegacyMc", "avn", "lfake.LegacyMc$Font", "avh", "lfake.LegacyMc$Opts");
        Map<String, String> mem = Map.of("S", "instance", "k", "font", "m", "screen", "h", "player", "t", "options", "ao", "fps",
                "aC", "debug", "a", "drawWithShadow");
        LiteNames.Mapper m = new LiteNames.Mapper() {
            @Override
            public String cls(String d) {
                return cls.getOrDefault(d, d);
            }

            @Override
            public String field(String o, String name, String desc) {
                return mem.getOrDefault(name, name);
            }

            @Override
            public String method(String o, String name, String desc) {
                return mem.getOrDefault(name, name);
            }
        };
        LiteNames ln = new LiteNames(all, "l:1.8.9", m, cl);
        check(ln.has("mc.instance") && ln.has("mc.font") && ln.has("mc.player") && ln.has("draw") && ln.has("opt.debug"), "Legacy 1.8.9 uyeleri");
        LiteClient lc = new LiteClient();
        lc.init(ln, true, null, hud);
        lfake.LegacyMc.LOG.clear();
        lc.notify("kart kaydedildi");
        lc.frameForTest(new Object[] {null, 1f});
        check(lc.inWorld() && !lc.screenOpen() && lc.window() == 0, "Legacy: dunya/ekran, GLFW yok");
        check(lfake.LegacyMc.LOG.stream().anyMatch(s -> s.startsWith("ciz FPS") && s.endsWith(" 4,4"))
                && lfake.LegacyMc.LOG.contains("ciz kart kaydedildi 4,14"), "Legacy HUD ve bildirim: " + lfake.LegacyMc.LOG);
        check(LiteKeys.toLwjgl2('H') == 35 && LiteKeys.toLwjgl2('1') == 2 && LiteKeys.toLwjgl2('0') == 11 && LiteKeys.toLwjgl2(298) == 67
                && LiteKeys.toLwjgl2(340) == 42 && LiteKeys.toLwjgl2(-4) == -4 && LiteKeys.toLwjgl2(999) == -1, "LWJGL 2 tus kodlari");
        return fail;
    }
}
