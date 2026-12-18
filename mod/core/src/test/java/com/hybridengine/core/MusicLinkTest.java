package com.hybridengine.core;

import java.util.Properties;

/**
 * v7.3 MusicLink testleri (Minecraft gerekmez). CoreTest.main çağırır. Argümanla çalıştırılırsa
 * (<port> <anahtar>) launcher'ın music_test link-serve köprüsüyle uçtan uca konuşur.
 */
public final class MusicLinkTest {
    private static int fail;

    private static void check(boolean ok, String what) {
        System.out.println((ok ? "OK   " : "HATA ") + what);
        if (!ok) fail++;
    }

    static Properties props(String... kv) {
        Properties p = new Properties();
        for (int i = 0; i + 1 < kv.length; i += 2) p.setProperty(kv[i], kv[i + 1]);
        return p;
    }

    public static int run() {
        String key = "0123456789abcdef0123456789abcdef";
        MusicLink off = new MusicLink(new Properties());
        check(!off.enabled() && off.hud == MusicLink.Hud.TOAST && off.keys && off.corner.equals("tr"), "muzik: varsayilanlar, kopru kapali");
        off.tick(0);
        check(off.now() == null && MusicLink.gameMusicFactor == 1f, "muzik: kapaliyken is yok");
        check(!new MusicLink(props("music.port", "5000", "music.key", "KISA")).enabled(), "muzik: gecersiz anahtar");
        check(!new MusicLink(props("music.port", "70000", "music.key", key)).enabled(), "muzik: gecersiz port");
        MusicLink l = new MusicLink(props("music.port", "5000", "music.key", key, "music.hud", "pinned", "music.corner", "bl",
                "music.keys", "false", "music.gameMusic", "mute"));
        check(l.enabled() && l.hud == MusicLink.Hud.PINNED && l.corner.equals("bl") && !l.keys && l.gameMusicPref.equals("mute"), "muzik: ayarlar");

        MusicLink.Now n = MusicLink.parse("PPLM1 NP 7\tplaying\tRadyo\tTycho\tAwake\t60\tduck");
        check(n != null && n.serial() == 7 && n.playing() && n.artist().equals("Tycho") && n.title().equals("Awake") && n.volume() == 60
                && n.gameMusic().equals("duck"), "muzik: NP satiri");
        check(MusicLink.parse("PPLM1 NP 1\tplaying\tx") == null && MusicLink.parse("PPLM1 XX 1") == null
                && MusicLink.parse("PPLM1 NP a\tp\ts\ta\tt\t1\td") == null, "muzik: bozuk satirlar");
        check(MusicLink.parse("PPLM1 NP 4294967295\tidle\t\t\t\t0\tkeep") != null, "muzik: buyuk seri (C++ unsigned)");

        MusicLink t = new MusicLink(props("music.port", "5000", "music.key", key));
        t.accept(n, 1000);
        check(t.visible(1000) && t.visible(4900) && !t.visible(5100), "muzik: toast 4 sn");
        check(t.alpha(4800) < 1f && t.alpha(2000) == 1f, "muzik: toast solmasi");
        t.accept(n, 5200);  // aynı şarkı: yeniden gösterilmez
        check(!t.visible(5300), "muzik: ayni sarki tekrar gosterilmez");
        t.accept(MusicLink.parse("PPLM1 NP 8\tplaying\tRadyo\tA\tB\t60\tduck"), 6000);
        check(t.visible(6100), "muzik: yeni sarki gosterilir");
        check(t.factor() == 0.25f, "muzik: oyun muzigi %25");
        t.accept(MusicLink.parse("PPLM1 NP 8\tpaused\tRadyo\tA\tB\t60\tduck"), 6200);
        check(t.factor() == 1f, "muzik: duraklatinca oyun muzigi geri");
        t.accept(MusicLink.parse("PPLM1 NP 8\tplaying\tRadyo\tA\tB\t60\tmute"), 6300);
        check(t.factor() == 0f, "muzik: susturma");
        check(MusicLink.clip("abcdef", 10).equals("abcdef") && MusicLink.clip("abcdefghijkl", 8).equals("abcde..."), "muzik: kisaltma");
        String emoji = "ab\uD83C\uDFB5cdefgh";  // vekil çift bölünmez
        check(!Character.isHighSurrogate(MusicLink.clip(emoji, 6).charAt(2)) || MusicLink.clip(emoji, 6).length() > 3, "muzik: vekil cift");
        return fail;
    }

    public static void main(String[] args) throws Exception {
        if (args.length == 2) {  // uçtan uca: launcher music_test link-serve
            MusicLink l = new MusicLink(props("music.port", args[0], "music.key", args[1]));
            long end = System.currentTimeMillis() + 8000;
            while (l.now() == null && System.currentTimeMillis() < end) {
                l.tick(System.currentTimeMillis());
                Thread.sleep(50);
            }
            MusicLink.Now n = l.now();
            check(n != null && n.title().equals("Ilk Sarki") && n.artist().equals("PPL Test") && n.playing(), "uctan uca: NP alindi");
            check(MusicLink.gameMusicFactor == 0.25f, "uctan uca: oyun muzigi kisildi");
            l.command("next");
            Thread.sleep(300);
            l.tick(System.currentTimeMillis());
            l.close();
        } else {
            run();
        }
        System.out.println(fail == 0 ? "MusicLinkTest: tum testler gecti" : "MusicLinkTest: " + fail + " hata");
        System.exit(fail == 0 ? 0 : 1);
    }
}
