package com.hybridengine.core;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

/** v7.4 genişletilmiş HUD: ayar okuma, konum kaydı (diğer satırlar korunur), biçimler, konum hesabı. CoreTest çağırır. */
public final class HudLayoutTest {
    private static int fail;

    private static void check(boolean ok, String what) {
        System.out.println((ok ? "OK   " : "HATA ") + what);
        if (!ok) fail++;
    }

    public static int run() throws Exception {
        HudLayout d = HudLayout.from(MusicLinkTest.props());
        check(d.on("main") && !d.on("coords") && !d.anyExtra() && d.editKey == 344 && d.editKeyName.equals("RIGHT_SHIFT"), "hud: varsayilanlar");
        HudLayout l = HudLayout.from(MusicLinkTest.props("hud.coords", "true", "hud.keys", "true", "hud.coords.x", "0.5", "hud.coords.y", "2",
                "hud.keys.x", "0.1", "hud.keys.scale", "9", "hud.armor.scale", "abc", "hud.editKey", "YOK"));
        HudLayout.Module c = l.get("coords"), k = l.get("keys");
        check(l.anyExtra() && c.placed() && c.x == 0.5f && c.y == 1f, "hud: konum okundu ve 0..1'e kisildi");
        check(!k.placed() && k.scale == 3f && l.get("armor").scale == 1f && l.editKey == 344, "hud: yarim konum yok sayildi, olcek 0.5..3, gecersiz tus");

        Path dir = Files.createTempDirectory("he-hud");
        Path f = dir.resolve("hybridengine.properties");
        String keep = "# yorum\nhud.fps=true\nppl.category=Şampiyon PvP\nquick.1.cmd=/warp a:b\nhud.coords.x=0.9\n";
        Files.writeString(f, keep, StandardCharsets.UTF_8);
        HudLayout s = HudLayout.load(f);
        s.get("coords").x = 0.25f;
        s.get("coords").y = 0.75f;
        s.get("potions").scale = 1.5f;
        check(s.save(f), "hud: kaydedildi");
        String out = Files.readString(f, StandardCharsets.UTF_8);
        check(out.contains("# yorum") && out.contains("ppl.category=Şampiyon PvP") && out.contains("quick.1.cmd=/warp a:b")
                && out.contains("hud.coords.x=0.2500") && out.contains("hud.coords.y=0.7500") && out.contains("hud.potions.scale=1.5000")
                && !out.contains("hud.coords.x=0.9") && !Files.exists(dir.resolve("hybridengine.properties.tmp")), "hud: diger satirlar bayt bayt korundu");
        HudLayout r = HudLayout.load(f);
        check(r.get("coords").x == 0.25f && r.get("potions").scale == 1.5f, "hud: geri okundu");
        r.reset();
        r.save(f);
        out = Files.readString(f, StandardCharsets.UTF_8);
        check(!out.contains("hud.coords.") && !out.contains("hud.potions.scale") && out.contains("ppl.category=Şampiyon PvP"), "hud: sifirla");

        check(HudLayout.coords(10.7, 64, -0.2).equals("XYZ: 10 / 64 / -1"), "hud: koordinat (floor)");
        check(HudLayout.facing(0).contains("Güney") && HudLayout.facing(180).contains("Kuzey") && HudLayout.facing(-90).contains("Doğu")
                && HudLayout.facing(90).contains("Batı") && HudLayout.facing(-180).contains("Kuzey") && HudLayout.facing(720 + 45).contains("Güneybatı"), "hud: yon");
        check(HudLayout.clock(7, 5).equals("Saat: 07:05"), "hud: saat");
        check(HudLayout.day(0).equals("Gün 1 | 06:00") && HudLayout.day(18000).equals("Gün 1 | 00:00") && HudLayout.day(24000 * 4 + 6000).equals("Gün 5 | 12:00")
                && HudLayout.day(-1).equals("Gün: -"), "hud: oyun gunu");
        check(HudLayout.speed(4.317).equals("Hız: 4.3 b/s") && HudLayout.speed(-1).equals("Hız: 0.0 b/s"), "hud: hiz");
        check(HudLayout.mem(512L << 20, 2048L << 20).equals("RAM: 512 / 2048 MB (%25)"), "hud: ram");
        check(HudLayout.duration(1800).equals("1:30") && HudLayout.duration(20 * 3725).equals("1:02:05") && HudLayout.duration(-1).equals("**:**"), "hud: iksir suresi");
        check(HudLayout.durabilityPct(0, 100) == 100 && HudLayout.durabilityPct(75, 100) == 25 && HudLayout.durabilityPct(5, 0) == -1
                && HudLayout.durabilityColor(80) == 0xFF55FF55 && HudLayout.durabilityColor(10) == 0xFFFF5555, "hud: dayaniklilik");
        check(HudLayout.toPx(1f, 400, 50) == 350 && HudLayout.toPx(0.5f, 400, 50) == 200 && HudLayout.toFrac(390, 400, 50) == 350 / 400f
                && HudLayout.toFrac(-5, 400, 50) == 0f, "hud: kutu ekran icinde");
        check(HudLayout.snap(4, 400, 50) == 0 && HudLayout.snap(347, 400, 50) == 350 && HudLayout.snap(178, 400, 50) == 175
                && HudLayout.snap(100, 400, 50) == 100, "hud: kenar/orta yapisma");
        HudLayout.Speedometer sp = new HudLayout.Speedometer();
        sp.sample(0, 0, 1);
        double v = sp.sample(3, 4, 1 + 1_000_000_000L);
        check(Math.abs(v - 5) < 1e-9 && sp.sample(1000, 0, 1 + 2_000_000_000L) == 0, "hud: hiz olcer (isinlanma sifir)");

        // HudLines: adaptör konum vermezse satır yok; verirse koordinat + yön + gün
        HudLines hl = new HudLines(CoreConfig.load(writeCfg(dir, "hud.fps=false\nhud.backend=false\nhud.coords=true\nhud.dir=true\nhud.day=true\nhud.mem=true\n")));
        check(hl.any(), "hud: HudLines ek modullerle acik");
        Host none = new TestHost(null, Float.NaN, -1);
        int n = hl.update(none);
        check(n == 1 && hl.line(0).startsWith("RAM: "), "hud: konumsuz adaptor yalnizca RAM");
        HudLines hl2 = new HudLines(CoreConfig.load(dir));
        int m = hl2.update(new TestHost(new double[] {1, 2, 3}, 180, 1000));
        check(m == 4 && hl2.line(0).equals("XYZ: 1 / 2 / 3") && hl2.line(1).contains("Kuzey") && hl2.line(2).startsWith("Gün 1"), "hud: adaptor satirlari");
        return fail;
    }

    private static Path writeCfg(Path dir, String s) throws Exception {
        Files.writeString(dir.resolve("hybridengine.properties"), s, StandardCharsets.UTF_8);
        return dir;
    }

    private record TestHost(double[] pos, float yawV, long day) implements Host {
        public long window() { return 0; }
        public boolean screenOpen() { return false; }
        public boolean inWorld() { return true; }
        public void sendCommand(String c) {}
        public void notify(String m) {}
        public int fps() { return 0; }
        public String gpu() { return ""; }
        public String renderer() { return "OpenGL"; }
        public String player() { return ""; }
        public int ping() { return -1; }
        @Override public double[] position() { return pos; }
        @Override public float yaw() { return yawV; }
        @Override public long dayTime() { return day; }
    }
}
