package com.hybridengine.core;

import java.nio.file.Files;
import java.nio.file.Path;

/**
 * Çekirdek birim testleri (Minecraft gerekmez): adaptör seçimi, tuş adları, ayar dosyası, kare istatistikleri, JSON.
 * Gradle: ./gradlew :core:coreTest (check'e bağlı). Bağımlılık yok, düz main.
 */
public final class CoreTest {
    private static int fail;

    private static void check(boolean ok, String what) {
        System.out.println((ok ? "OK   " : "HATA ") + what);
        if (!ok) fail++;
    }

    public static void main(String[] args) throws Exception {
        check(Adapters.forVersion("1.21.4").equals(Adapters.V1_21_4), "1.21.4");
        check(Adapters.forVersion("1.21.7").equals(Adapters.V1_21_8) && Adapters.forVersion("1.21.8").equals(Adapters.V1_21_8), "1.21.7-1.21.8");
        check(Adapters.forVersion("1.21.11").equals(Adapters.V1_21_11), "1.21.11");
        check(Adapters.forVersion("26.4").equals(Adapters.V26_4) && Adapters.forVersion("26.4.1").equals(Adapters.V26_4)
                && Adapters.forVersion("26.4.1-rc-1").equals(Adapters.V26_4), "26.4.x");
        // v7.2: tam adaptörü olmayan her Fabric (1.14+) ve Legacy Fabric sürümü Lite ile
        check(Adapters.forVersion("1.21.5").equals(Adapters.LITE) && Adapters.forVersion("1.21.10").equals(Adapters.LITE)
                && Adapters.forVersion("26.3").equals(Adapters.LITE) && Adapters.forVersion("1.14").equals(Adapters.LITE)
                && Adapters.forVersion("1.16.5").equals(Adapters.LITE) && Adapters.forVersion("1.20.1-rc.1").equals(Adapters.LITE)
                && Adapters.forVersion("1.8.9").equals(Adapters.LITE) && Adapters.forVersion("1.12.2").equals(Adapters.LITE), "Lite surumleri");
        check(Adapters.forVersion("1.13").isEmpty() && Adapters.forVersion("1.2.5").isEmpty() && Adapters.forVersion("b1.7.3").isEmpty()
                && Adapters.forVersion("").isEmpty() && Adapters.forVersion("1.12.1").isEmpty(), "desteklenmeyen surumler (Fabric/Legacy Fabric yok)");
        check(Adapters.liteNamespace("1.16.5").equals("i") && Adapters.liteNamespace("1.21.11").equals("i")
                && Adapters.liteNamespace("26.1").equals("o") && Adapters.liteNamespace("1.8.9").equals("l:1.8.9")
                && Adapters.liteNamespace("1.13.2").equals("l:1.13.2"), "Lite ad alanlari");

        // v7.0 macOS Universal dylib eşlemesi (Apple Silicon "aarch64", Intel "x86_64"); Android ve Windows değişmedi.
        check("/natives/macos/libhybridengine.dylib".equals(com.hybridengine.NativeBridge.nativeResourceFor("Mac OS X", "aarch64", false))
                && "/natives/macos/libhybridengine.dylib".equals(com.hybridengine.NativeBridge.nativeResourceFor("Mac OS X", "x86_64", false))
                && "/natives/android-arm64/libengine.so".equals(com.hybridengine.NativeBridge.nativeResourceFor("Linux", "aarch64", true))
                && "/natives/win64/engine.dll".equals(com.hybridengine.NativeBridge.nativeResourceFor("Windows 11", "amd64", false))
                && com.hybridengine.NativeBridge.nativeResourceFor("Linux", "aarch64", false) == null, "native kaynak yolu (macOS)");
        check(KeyNames.code("H") == 'H' && KeyNames.code("F9") == 298 && KeyNames.code("MOUSE4") == -4 && KeyNames.code("LEFT_ALT") == 342, "tus kodlari");
        check(KeyNames.code("F13") == Integer.MIN_VALUE && KeyNames.code("") == Integer.MIN_VALUE && KeyNames.code("h") == Integer.MIN_VALUE, "gecersiz tuslar");

        Path dir = Files.createTempDirectory("he-core");
        Files.writeString(dir.resolve("hybridengine.properties"), String.join("\n",
                "quick.count=4", "quick.1.key=H", "quick.1.cmd=/hub", "quick.2.key=", "quick.2.cmd=/spawn",
                "quick.3.key=MOUSE5", "quick.3.cmd=/warp pvp", "quick.4.key=J", "quick.4.cmd=lobby",
                "quick.5.key=K", "quick.5.cmd=/sayilmaz", "analysis.enabled=true", "analysis.intervalMs=1", "ppl.category=PvP", "hud.cps=true"));
        CoreConfig c = CoreConfig.load(dir);
        check(c.quick.size() == 2 && c.quick.get(0).command().equals("hub") && c.quick.get(1).key() == -5
                && c.quick.get(1).command().equals("warp pvp"), "kisa komutlar (gecersiz ve sayi disi atlandi)");
        check(c.analysis && c.analysisIntervalMs == 2 && c.category.equals("PvP") && c.hudCps && c.benchKey == 298, "analiz, kategori, kart tusu");
        CoreConfig none = CoreConfig.load(dir.resolve("yok"));
        check(none.quick.isEmpty() && !none.analysis && none.hudFps && none.benchKey == 298, "dosya yok: varsayilanlar");
        check(none.hudBackend && none.gfxPref.equals("auto") && c.hudBackend, "v5.0: backend satiri varsayilan acik, tercih auto");
        check(none.watermark && c.watermark, "7.6: PPL filigrani varsayilan acik");
        java.util.Properties wp = new java.util.Properties();
        wp.setProperty("hud.watermark", " FALSE ");
        check(!Watermark.enabled(wp) && Watermark.enabled(new java.util.Properties()), "7.6: hud.watermark=false kapatir");
        check((Watermark.COLOR >>> 24) > 0 && (Watermark.BACK >>> 24) > 0 && Watermark.TEXT.equals("PPL"), "7.6: filigran alfasi > 0 (1.21.6+ gorunur)");
        {  // nokta harfler: 3x5 "P P L", çakışmasız, gölge dahil ekranın içinde, sol altta
            boolean[][] px = new boolean[Watermark.H][Watermark.W];
            boolean overlap = false;
            int[] box = {Integer.MAX_VALUE, Integer.MAX_VALUE, Integer.MIN_VALUE, Integer.MIN_VALUE};
            int[] n = {0};
            Watermark.draw((x1, y1, x2, y2, argb) -> {
                n[0]++;
                box[0] = Math.min(box[0], x1); box[1] = Math.min(box[1], y1); box[2] = Math.max(box[2], x2); box[3] = Math.max(box[3], y2);
            }, 240);
            for (int i = 0; i < Watermark.RECTS.length; i += 4)
                for (int y = 0; y < Watermark.RECTS[i + 3]; y++)
                    for (int x = 0; x < Watermark.RECTS[i + 2]; x++) {
                        int yy = Watermark.RECTS[i + 1] + y, xx = Watermark.RECTS[i] + x;
                        overlap |= px[yy][xx];
                        px[yy][xx] = true;
                    }
            StringBuilder art = new StringBuilder();
            for (boolean[] row : px) {
                for (boolean b : row) art.append(b ? '#' : '.');
                art.append('/');
            }
            check(art.toString().equals("###.###.#../#.#.#.#.#../###.###.#../#...#...#../#...#...###/") && !overlap,
                    "7.6: filigran harfleri PPL, dikdortgenler cakismiyor: " + art);
            check(n[0] == 11 && box[0] == 1 && box[1] == 240 - 2 - 7 && box[2] == 2 + 12 && box[3] == 240 - 2,
                    "7.6: filigran sol alt kosede, zemin dahil ekranin icinde (11 dolgu)");
        }

        FrameClock fc = new FrameClock();
        check(fc.stats(60) == null, "kare yokken istatistik yok");
        fc.frame();
        for (int i = 0; i < 120; i++) {
            Thread.sleep(i == 60 ? 40 : 4);
            fc.frame();
        }
        FrameClock.Stats s = fc.stats(60);
        check(s != null && s.frames() == 120, "120 kare");
        check(s.avgFps() > 50 && s.avgFps() < 260 && s.low1Fps() < 30 && s.peakFps() >= s.avgFps(), "ortalama, %1 dusuk (40 ms takilma), zirve");

        FrameClock fs = new FrameClock();  // v5.1 saniye başına seri
        check(fs.series().length == 0, "v5.1 seri bos");
        fs.frame();
        for (int i = 0; i < 230; i++) {
            Thread.sleep(i == 100 ? 60 : 9);
            fs.frame();
        }
        float[][] ser = fs.series();
        float worst = 0;
        for (float[] p : ser) worst = Math.max(worst, p[1]);
        check(ser.length >= 1 && ser.length <= 3 && ser[0][0] > 5 && ser[0][0] < 40 && ser[0][1] >= ser[0][0], "v5.1 saniye basina ortalama/en kotu");
        check(worst >= 55, "v5.1 takilma seride gorunur (" + worst + " ms)");
        check(Json.num2(16.666).equals("16.67"), "v5.1 iki ondalik");

        check(Json.q("a\"b\\c\n").equals("\"a\\\"b\\\\c\\n\"") && Json.num(1.5).equals("1.500") && Json.num(Double.NaN).equals("0"), "json");
        check(CoreConfig.validCommand("/hub") && !CoreConfig.validCommand("hub") && !CoreConfig.validCommand("/ x"), "komut dogrulama");
        gfx(dir);
        facePacker();
        governor();
        v75();
        // 7.1.1 oyuncu LOD eşikleri ve Android ekran Hz geçersiz kılması
        PlayerLodPolicy.configure(PlayerLodPolicy.DEFAULT_DETAIL, PlayerLodPolicy.DEFAULT_NAME, PlayerLodPolicy.DEFAULT_SHADOW);
        check(PlayerLodPolicy.cuts(4 * 4, 0) == 0 && PlayerLodPolicy.cuts(4 * 4, 3) == 0, "oyuncu LOD: 4 blok (F5 kendi karakter) hic kesilmez");
        check(PlayerLodPolicy.cuts(13 * 13, 0) == PlayerLodPolicy.SHADOW, "oyuncu LOD: 13 blok yalniz golge");
        check(PlayerLodPolicy.cuts(30 * 30, 0) == (PlayerLodPolicy.SHADOW | PlayerLodPolicy.DETAIL), "oyuncu LOD: 30 blok golge + susler");
        check(PlayerLodPolicy.cuts(50 * 50, 0) == (PlayerLodPolicy.SHADOW | PlayerLodPolicy.DETAIL | PlayerLodPolicy.NAME), "oyuncu LOD: 50 blok hepsi");
        check(PlayerLodPolicy.cuts(7 * 7, 2) == PlayerLodPolicy.SHADOW && PlayerLodPolicy.cuts(21 * 21, 2) == 7, "oyuncu LOD: baskida esikler yariya (en az 6 blok)");
        PlayerLodPolicy.configure(0, PlayerLodPolicy.parse("off", 40), PlayerLodPolicy.parse("2", 12));
        check(PlayerLodPolicy.cuts(100 * 100, 0) == PlayerLodPolicy.SHADOW && PlayerLodPolicy.cuts(5 * 5, 0) == 0, "oyuncu LOD: 0/off kapali, 2 blok -> 6");
        check(PlayerLodPolicy.parse("abc", 24) == 24 && PlayerLodPolicy.parse(null, 12) == 12 && PlayerLodPolicy.parse("-3", 5) == 0, "oyuncu LOD: ayar ayristirma");
        PlayerLodPolicy.configure(PlayerLodPolicy.DEFAULT_DETAIL, PlayerLodPolicy.DEFAULT_NAME, PlayerLodPolicy.DEFAULT_SHADOW);
        check(DisplayHz.parse("120") == 120 && DisplayHz.parse("119.88") == 120 && DisplayHz.parse(" 144 ") == 144, "ekran Hz: gecerli");
        check(DisplayHz.parse(null) == 0 && DisplayHz.parse("") == 0 && DisplayHz.parse("10") == 0 && DisplayHz.parse("x") == 0
                && DisplayHz.parse("5000") == 0, "ekran Hz: gecersiz -> 0 (GLFW degeri)");

        check(Log.format("a {} b {}", new Object[] {1, "x"}, 2).equals("a 1 b x")
                && Log.format("{} {}", new Object[] {7}, 1).equals("7 {}") && Log.format("yok", null, 0).equals("yok"),
                "Log yer tutuculari (v7.2)");
        Log.get("HybridEngine/Test").info("Log calisiyor {}", 1);
        fail += com.hybridengine.lite.LiteTest.run(CoreConfig.load(dir.resolve("lite-yok")));

        fail += MusicLinkTest.run();  // v7.3 Müzik Merkezi köprüsü
        fail += HudLayoutTest.run();  // v7.4 genişletilmiş HUD
        fail += HorizonTest.run();  // 7.5 Uzak Ufuk
        dynRes();
        frameGenPacer();  // 7.8 dinamik cozunurluk
        System.out.println("core: " + (fail == 0 ? "tum testler gecti" : "BASARISIZ") + " (" + fail + " hata)");
        System.exit(fail == 0 ? 0 : 1);
    
    }

    private static Governor.Sample smp(long sec, double avg, double low1, boolean battery, double temp, double heap) {
        return new Governor.Sample(sec, avg, low1, 1000 / Math.max(1, avg), Double.NaN, battery ? 55 : 90, battery, temp, heap,
                60, 0, 0, false);
    }

    /** v7.1 donanım bekçisi: pil, ısı (histerezis), uyarlanır hedef, düşük RAM, darboğaz. */
    // 7.5: temporal upscale jitter dizisi, BC7 kodlayıcı, doku akışı kararı, mob LOD, yığın sınırı.
    private static void v75() {
        // Halton: bilinen ilk değerler ve [0,1) aralığı, 16 adımda tekrar yok.
        check(TemporalMath.halton(1, 2) == 0.5 && TemporalMath.halton(2, 2) == 0.25 && TemporalMath.halton(3, 2) == 0.75
                && Math.abs(TemporalMath.halton(1, 3) - 1.0 / 3) < 1e-12 && Math.abs(TemporalMath.halton(2, 3) - 2.0 / 3) < 1e-12, "halton 2,3");
        java.util.Set<Long> seen = new java.util.HashSet<>();
        boolean range = true;
        for (int i = 1; i <= 16; i++) {
            double x = TemporalMath.halton(i, 2), y = TemporalMath.halton(i, 3);
            range &= x >= 0 && x < 1 && y >= 0 && y < 1;
            seen.add(Math.round(x * 1e6) * 10_000_000L + Math.round(y * 1e6));
        }
        check(range && seen.size() == 16, "halton 16 farkli alt piksel konumu");

        // BC7: düz renk ve opak/saydam alfa birebir; yumuşak geçişte küçük hata; her blok mod 6 ve çözülebilir.
        Bc7.Scratch sc = new Bc7.Scratch();
        byte[] out = new byte[16];
        int[] blk = new int[16], dec = new int[16];
        java.util.Arrays.fill(blk, 0xFF336699);
        Bc7.encode(blk, out, 0, sc);
        check(Bc7.decode(out, 0, dec) && java.util.Arrays.equals(blk, dec), "bc7 duz renk birebir");
        for (int i = 0; i < 16; i++) blk[i] = (i & 1) == 0 ? 0xFF000000 : 0x00FFFFFF;
        Bc7.encode(blk, out, 0, sc);
        Bc7.decode(out, 0, dec);
        boolean alphaExact = true;
        for (int i = 0; i < 16; i++) alphaExact &= (dec[i] >>> 24) == (blk[i] >>> 24);
        check(alphaExact, "bc7 alfa 0/255 birebir (kesik doku kenarlari)");
        boolean flatAll = true;
        for (int t = 0; t < 300; t++) {
            java.util.Arrays.fill(blk, new java.util.Random(t).nextInt());
            Bc7.encode(blk, out, 0, sc);
            Bc7.decode(out, 0, dec);
            flatAll &= java.util.Arrays.equals(blk, dec);
        }
        check(flatAll, "bc7 300 rastgele duz renk birebir");
        java.util.Random rnd = new java.util.Random(7);
        double worst = 0, sum = 0;
        int blocks = 2000;
        boolean allMode6 = true;
        for (int b = 0; b < blocks; b++) {
            int r0 = rnd.nextInt(256), g0 = rnd.nextInt(256), b0 = rnd.nextInt(256);
            int dr = rnd.nextInt(41) - 20, dg = rnd.nextInt(41) - 20, db = rnd.nextInt(41) - 20;
            for (int i = 0; i < 16; i++) {
                int x = i & 3, y = i >> 2;
                int r = clamp(r0 + dr * (x + y) / 3 + rnd.nextInt(5) - 2), g = clamp(g0 + dg * (x + y) / 3 + rnd.nextInt(5) - 2);
                int bb = clamp(b0 + db * (x + y) / 3 + rnd.nextInt(5) - 2);
                blk[i] = r | g << 8 | bb << 16 | 0xFF << 24;
            }
            Bc7.encode(blk, out, 0, sc);
            allMode6 &= Bc7.decode(out, 0, dec);
            double se = 0;
            for (int i = 0; i < 16; i++) {
                for (int c = 0; c < 32; c += 8) {
                    int d = ((blk[i] >>> c) & 0xFF) - ((dec[i] >>> c) & 0xFF);
                    se += d * d;
                }
            }
            double rmse = Math.sqrt(se / 64);
            worst = Math.max(worst, rmse);
            sum += rmse;
        }
        double psnr = 20 * Math.log10(255 / Math.max(1e-9, sum / blocks));
        check(allMode6 && psnr > 38 && worst < 8, String.format("bc7 yumusak doku kalitesi (PSNR %.1f dB, en kotu RMSE %.2f)", psnr, worst));
        check(Bc7.levelBytes(1024, 512) == 1024L * 512 && Bc7.levelBytes(2, 1) == 16 && Bc7.levelBytes(6, 6) == 64, "bc7 seviye boyutu");

        // Doku akışı kararı
        check(!TexturePolicy.compress(TexturePolicy.Mode.AUTO, 1024, 512, true)
                && TexturePolicy.compress(TexturePolicy.Mode.AUTO, 4096, 4096, true)
                && !TexturePolicy.compress(TexturePolicy.Mode.AUTO, 8192, 8192, false)
                && TexturePolicy.compress(TexturePolicy.Mode.ON, 1024, 512, true)
                && !TexturePolicy.compress(TexturePolicy.Mode.OFF, 16384, 16384, true), "doku sikistirma karari (vanilla atlas dokunulmaz)");
        check(TexturePolicy.parse("off") == TexturePolicy.Mode.OFF && TexturePolicy.parse("BC7") == TexturePolicy.Mode.ON
                && TexturePolicy.parse(null) == TexturePolicy.Mode.AUTO && TexturePolicy.parse("x") == TexturePolicy.Mode.AUTO, "texture.compress ayari");
        long full = TexturePolicy.compressedBytes(8192, 8192, 5, 0);
        check(full == (8192L * 8192 + 4096L * 4096 + 2048L * 2048 + 1024L * 1024 + 512L * 512), "bc7 atlas toplam boyut");
        check(TexturePolicy.skipTop(8192, 8192, 5, 0) == 0 && TexturePolicy.skipTop(8192, 8192, 5, 8L * 1024 * 1024) == 0
                && TexturePolicy.skipTop(8192, 8192, 5, 100L * 1024) == 1 && TexturePolicy.skipTop(8192, 8192, 1, 1) == 0,
                "VRAM butcesi: sigmazsa en buyuk seviye atlanir");

        // Mob LOD
        check(MobLodPolicy.cuts(10 * 10, 0) == 0 && MobLodPolicy.cuts(40 * 40, 0) == MobLodPolicy.DETAIL
                && MobLodPolicy.cuts(60 * 60, 0) == (MobLodPolicy.DETAIL | MobLodPolicy.NAME)
                && MobLodPolicy.cuts(20 * 20, 2) == MobLodPolicy.DETAIL && MobLodPolicy.cuts(15 * 15, 3) == 0, "mob LOD esikleri (baski yari)");

        // Yığın sınırı
        ClumpCounter cc = new ClumpCounter(64);
        cc.newFrame(1);
        long cellA = ClumpCounter.cell(10, 64, -3, 1), cellB = ClumpCounter.cell(10, 64, -3, 2), cellC = ClumpCounter.cell(11, 64, -3, 1);
        int drawnA = 0;
        for (int i = 0; i < 50; i++) if (!cc.over(cellA, 4)) drawnA++;
        check(drawnA == 4 && !cc.over(cellB, 2) && !cc.over(cellC, 4), "yigin: hucre basina 4 esya, tur ve hucre ayri");
        cc.newFrame(2);
        check(!cc.over(cellA, 4), "yigin: yeni karede sifirlanir");
        ClumpCounter tiny = new ClumpCounter(8);
        tiny.newFrame(1);
        boolean allDrawn = true;
        for (int i = 0; i < 20; i++) allDrawn &= !tiny.over(ClumpCounter.cell(i, 0, 0, 1), 1);
        check(allDrawn, "yigin: tablo dolunca hicbir sey gizlenmez");
        check(ClumpCounter.cell(-1, 0, 0, 1) != ClumpCounter.cell(1, 0, 0, 1) && ClumpCounter.cell(0, -64, 0, 1) != ClumpCounter.cell(0, 64, 0, 1), "yigin: negatif koordinat");
    }


    // 7.8.1 kare uretimi butcesi. VSync modeli: depth = swap kuyrugu (0: swap yenilemeye kadar bekletir, kati surucu).
    // at: ek karelerin kare icindeki yeri (0..1). Doner: {gercek/sn, sunulan/sn} (son yari). work ms, warp = ek karenin maliyeti yok sayilir.
    private static double[] fgSim(FrameGenPacer p, double workMs, double at, int depth, double seconds) {
        final double period = 1e9 / 60, work = workMs * 1e6;
        double t = 0, slot = 0, half = seconds * 5e8;  // slot: en son swap'in gosterilecegi yenileme
        int real = 0, shown = 0;
        while (t < seconds * 1e9) {
            int n = p == null ? 0 : p.begin((long) t + 1);
            for (int j = 0; j <= n; j++) {  // ek kareler isin "at" kadari bitince baslar, son swap gercek kare
                t += n == 0 ? work : j == n ? work * (1 - at) : j == 0 ? work * at : 0;
                slot = Math.max(slot + 1, Math.ceil(t / period));
                t = Math.max(t, (slot - depth) * period);
                if (t > half) shown++;
            }
            if (t > half) real++;
        }
        return new double[] {real / (seconds / 2), shown / (seconds / 2)};
    }

    // 20 sn agir sahne, sonra 4 ms: son 30 gercek karenin ortalamasi yeniden ekran hizina ulasana kadar gecen sn.
    private static double fgRecover(FrameGenPacer p, double heavyMs, int depth) {
        final double period = 1e9 / 60, light = 20e9;
        double t = 0, slot = 0;
        double[] at = new double[30];
        for (int f = 0; t < light + 60e9; f++) {
            double work = (t < light ? heavyMs : 4) * 1e6;
            int n = p.begin((long) t + 1);
            for (int j = 0; j <= n; j++) {
                t += work / (n + 1);
                slot = Math.max(slot + 1, Math.ceil(t / period));
                t = Math.max(t, (slot - depth) * period);
            }
            double old = at[f % 30];
            at[f % 30] = t;
            if (old > light && (t - old) / 30 < period * 1.03) return (old - light) / 1e9;
        }
        return 60;
    }

    private static void frameGenPacer() {
        double period = 1e9 / 60;
        FrameGenPacer p = new FrameGenPacer();
        p.configure(2, period);
        double[] r = fgSim(p, 4, 0.5, 2, 20);
        check(!p.engaged() && p.trials == 0 && r[0] == r[1], "karebutce: oyun ekran hizindaysa ek kare ve kopya yok");
        for (double w : new double[] {20, 25, 33, 45}) {
            p = new FrameGenPacer();
            p.configure(2, period);
            double[] off = fgSim(null, w, 0.5, 2, 40), on = fgSim(p, w, 0.5, 2, 40);
            check(p.engaged() && on[0] >= off[0] * 0.97, "karebutce: kuyruklu VSync, is " + w + " ms: gercek FPS dusmez ("
                    + off[0] + " -> " + on[0] + ")");
            double want = Math.min(60, off[0] * 3) * 0.88;
            check(on[1] >= want && on[1] <= 60.5, "karebutce: kuyruklu VSync, is " + w + " ms: ekran dolar ("
                    + off[1] + " -> " + on[1] + ")");
        }
        // Kati surucu: kare ortasindaki ek kare bedava, sondaki gercek kareyi bir yenileme geciktirir -> geri cekilir
        p = new FrameGenPacer();
        p.configure(2, period);
        double[] mid = fgSim(p, 20, 0.5, 0, 40);
        check(p.engaged() && mid[0] >= 29.5 && mid[1] >= 55, "karebutce: kati surucu, kare ortasi: " + mid[0] + " -> " + mid[1]);
        p = new FrameGenPacer();
        p.configure(2, period);
        double[] off = fgSim(null, 20, 0.9, 0, 120), on = fgSim(p, 20, 0.9, 0, 120);
        check(p.failures >= 1 && on[0] >= off[0] * 0.95, "karebutce: kati surucude geri cekilir (" + off[0] + " -> " + on[0]
                + ", basarisiz deneme " + p.failures + ")");
        // Agir sahne (25 ms) biter, oyun yine 60+ FPS'e yeter: ek kareler kuyrugu doldurup gercek FPS'i asagida tutmamali
        for (double heavy : new double[] {20, 25, 40}) {
            p = new FrameGenPacer();
            p.configure(2, period);
            double back = fgRecover(p, heavy, 2);
            check(!p.engaged() && back <= 1, "karebutce: " + heavy + " ms sahne bitince gercek 60 FPS'e donus " + back + " sn");
        }
        // Sinir (VSync kapali): swap bekletmez; sahne hafifleyince durur, agirlasinca yeniden baslar
        p = new FrameGenPacer();
        p.configure(2, period);
        long t = 1;
        int n = 0, frames = 0;
        for (int i = 0; i < 1000; i++, frames++) n += p.begin(t += 25_000_000L);
        check(p.engaged() && (frames + n) / (t / 1e9) <= 60.5 && n > 250, "karebutce: sinir + 40 FPS -> toplam <= 60 (" + n + ")");
        for (int i = 0; i < 400; i++) p.begin(t += 5_000_000L);
        check(!p.engaged(), "karebutce: 200 FPS'te durur");
        for (int i = 0; i < 200; i++) p.begin(t += 25_000_000L);
        check(p.engaged(), "karebutce: yeniden baslar");
        p.begin(t += 2_000_000_000L);
        check(p.engaged() && p.begin(t += 25_000_000L) <= 2, "karebutce: takilma ek kare patlamasi yapmaz");
        p.configure(1, period);
        check(!p.engaged(), "karebutce: ayar degisince yeniden olculur");
    }

    // 7.8 dinamik cozunurluk karar mantigi. GPU darbogazi modeli: kare = 2 + 28 * (olcek/100)^2 ms.
    private static double gpuFrame(DynResPolicy p) {
        double s = p.scale() / 100.0;
        return 2 + 28 * s * s;
    }

    private static void dynRes() {
        DynResPolicy p = new DynResPolicy().configure(100, 50, 60);  // hedef 16.67 ms
        p.reset();
        long t = 0;
        boolean changed = false;
        for (int i = 0; i < 14; i++) changed |= p.frame(gpuFrame(p), t += 30);
        check(!changed && p.scale() == 100, "dinres: ilk karelerde karar yok");
        for (int i = 0; i < 400; i++) p.frame(gpuFrame(p), t += (long) gpuFrame(p));
        double f = gpuFrame(p);
        check(p.scale() < 100 && p.scale() >= 50 && f <= 16.67 * 1.05 && p.reverts <= 1,
                "dinres: GPU darbogazinda hedefe iner (" + p.scale() + ", " + String.format("%.1f", f) + " ms)");
        int settled = p.scale(), drops = p.drops, rises = p.rises;
        for (int i = 0; i < 2000; i++) p.frame(gpuFrame(p), t += (long) gpuFrame(p));
        check(Math.abs(p.scale() - settled) <= DynResPolicy.STEP && p.drops - drops <= 1 && p.rises - rises <= 1,
                "dinres: oturunca salinmaz (" + settled + " -> " + p.scale() + ")");
        // Hafif sahne: 1.5 sn'de bir +5, sonunda tavan
        long start = t;
        for (int i = 0; i < 100; i++) p.frame(6, t += 6);
        check(p.scale() <= settled + 5, "dinres: yukselis yavas (" + p.scale() + ")");
        while (t - start < 30_000) p.frame(6, t += 6);
        check(p.scale() == 100, "dinres: hafif sahnede tavana doner (" + p.scale() + ")");
        // CPU darbogazi: kare 30 ms, olcekten bagimsiz -> deneme geri alinir, sonra engellenir
        DynResPolicy c = new DynResPolicy().configure(100, 50, 60);
        c.reset();
        t = 0;
        for (int i = 0; i < 60; i++) c.frame(30, t += 30);  // 1.8 sn
        check(c.scale() == 100 && c.reverts == 1 && c.cpuBound(t), "dinres: CPU darbogazinda deneme geri alinir");
        long cpuStart = t;
        int lowFrames = 0, frames = 0;
        while (t - cpuStart < 60_000) {
            c.frame(30, t += 30);
            frames++;
            if (c.scale() < 100) lowFrames++;
        }
        check(lowFrames * 20 < frames, "dinres: CPU darbogazinda zamanin %95+'i tam cozunurluk (" + lowFrames + "/" + frames + ")");
        // Tavan elle secilen olcek
        DynResPolicy m = new DynResPolicy().configure(80, 50, 60);
        m.reset();
        check(m.scale() == 80, "dinres: tavan render.scale");
        t = 0;
        for (int i = 0; i < 3000; i++) m.frame(8, t += 8);
        check(m.scale() == 80, "dinres: tavanin ustune cikmaz");
        // Taban
        DynResPolicy h = new DynResPolicy().configure(100, 50, 60);
        h.reset();
        t = 0;
        for (int i = 0; i < 3000; i++) h.frame(60 * (h.scale() / 100.0) * (h.scale() / 100.0) + 40, t += 50);
        check(h.scale() == 50, "dinres: taban %50 asilmaz (" + h.scale() + ")");
        check(!h.frame(0, t) && !h.frame(5000, t), "dinres: gecersiz kare suresi yok sayilir");
        // VSync / FPS siniri: kare suresi hedefe sabit (bekleme dahil). Is yuku 0.5 + 14 * s^2 ms (s=1'de 14.5 < 16.67).
        DynResPolicy v = new DynResPolicy().configure(100, 50, 60);
        v.reset();
        t = 0;
        for (int i = 0; i < 400; i++) v.frame(gpuFrame(v), t += 30);  // agir sahne: olcek duser
        int heavy = v.scale();
        int vs = 0;
        for (int i = 0; i < 4000; i++) {  // sahne hafifledi ama vsync 16.67'ye kilitli
            double work = 0.5 + 14 * (v.scale() / 100.0) * (v.scale() / 100.0);
            v.frame(Math.max(16.67, work), t += 17);
        }
        check(heavy < 100 && v.scale() == 100, "dinres: vsync altinda yukari deneme tavana dondurur (" + heavy + " -> " + v.scale() + ")");
        // VSync, sinirda agir sahne: yukari deneme hedefi kacirinca geri alinir
        DynResPolicy w = new DynResPolicy().configure(100, 50, 60);
        w.reset();
        t = 0;
        int above = 0;
        for (int i = 0; i < 6000; i++) {  // is = 16 ms @%80, %85'te 18 ms
            double s2 = (w.scale() / 100.0) * (w.scale() / 100.0);
            double work = 25 * s2;
            double fr = work <= 16.67 ? 16.67 : 33.3;  // kacan vsync = iki kat
            w.frame(fr, t += (long) fr);
            if (i > 1000 && fr > 17) above++;
        }
        check(above * 10 < 5000, "dinres: vsync sinirinda kacan kare orani dusuk (" + above + "/5000, olcek " + w.scale() + ")");
    }

    private static int clamp(int v) {
        return v < 0 ? 0 : Math.min(255, v);
    }

    private static void governor() {
        Governor g = new Governor();
        g.step(smp(0, 200, 190, false, Double.NaN, 40));
        check(g.cap == 0 && g.health.contains("prizde"), "v7.1 bekci: normalde sinir yok");
        g.step(smp(1, 200, 190, true, Double.NaN, 40));
        check(g.cap == 30 && g.capReason.equals("pil") && g.bottleneck.startsWith("CPU/GPU") == false, "v7.1 bekci: pilde 30 FPS");
        g.batteryGuard = false;
        g.step(smp(2, 200, 190, true, 91, 40));
        check(g.cap == 30 && g.capReason.equals("isi"), "v7.1 bekci: 90 C ustu 30 FPS");
        g.step(smp(3, 200, 190, true, 85, 40));
        check(g.cap == 30, "v7.1 bekci: 85 C'de sicak kalir (histerezis)");
        g.step(smp(4, 200, 190, true, 79, 40));
        check(g.cap == 0, "v7.1 bekci: 80 C alti sinir kalkar");
        Governor a = new Governor();
        for (int i = 0; i < 3; i++) a.step(smp(10 + i, 240, 60, false, Double.NaN, 40));
        check(a.cap == 85 && a.capReason.startsWith("uyarlanir"), "v7.1 uyarlanir hedef: takilmada %1 dusuk x1.4 (" + a.cap + ")");
        for (int i = 0; i < 10; i++) a.step(smp(20 + i, 85, 80, false, Double.NaN, 40));
        check(a.cap == 98, "v7.1 uyarlanir hedef: kararli 10 sn sonra %15 gevser (" + a.cap + ")");
        // 7.1.2: uyarlanır sınır ekran Hz'inin altına inmez (telefonda 300 FPS -> 60 kilidi hatası)
        Governor ph = new Governor();
        for (int i = 0; i < 3; i++) ph.step(new Governor.Sample(10 + i, 300, 40, 3.3, Double.NaN, -1, false, Double.NaN, 40, 120, 0, 0, false));
        check(ph.cap == 120, "7.1.2 uyarlanir hedef: en az ekran Hz'i (" + ph.cap + ")");
        boolean act = false;
        for (int i = 0; i < 3; i++) act |= a.step(smp(40 + i, 85, 80, false, Double.NaN, 92));
        boolean again = a.step(smp(44, 85, 80, false, Double.NaN, 92)) || a.step(smp(45, 85, 80, false, Double.NaN, 92))
                || a.step(smp(46, 85, 80, false, Double.NaN, 92));
        check(act && !again, "v7.1 dusuk RAM: 3 sn sonra bir kez, 60 sn araliklarla");
        Governor b = new Governor();
        b.adaptive = false;
        b.step(new Governor.Sample(1, 100, 90, 10, 9.5, -1, false, Double.NaN, 30, 60, 900, 4000, false));
        check(b.bottleneck.startsWith("GPU") && b.health.contains("VRAM 900/4000"), "v7.1 darbogaz: GPU, saglik VRAM");
        b.step(new Governor.Sample(2, 100, 90, 10, 3.0, -1, false, Double.NaN, 30, 60, 0, 0, false));
        check(b.bottleneck.startsWith("CPU"), "v7.1 darbogaz: CPU");
    }

    /** v7.1 hibrit Vulkan arazi paketleyicisi: native pack.h ile aynı bitler, tanıma ve ret nedenleri. */
    private static void facePacker() {
        int[] ao = {0, 1, 2, 3};
        long c = FacePacker.encodeCompact(15, 0, 7, 5, 12345, 6, 3, 200, 10, 15, ao);
        check(c == 0x688FAC87981CD70FL, "v7.1 kompakt paket altin deger (pack_test ile ayni)");
        long[] w = new long[2];
        FacePacker.encodeWide(15, 0, 7, 5, 12345, 6, 3, 200, new int[] {160, 160, 33, 160}, new int[] {240, 240, 240, 7}, ao, w, 0);
        check(w[0] == 0x00688C87981CD70FL && w[1] == 0x07A0F021F0A0F0A0L, "v7.1 genis paket altin deger");

        float[] shade = {0.5F, 1.0F, 0.8F, 0.8F, 0.6F, 0.6F};
        int[] white = {-1, -1, -1, -1};
        int[] light = {0xF000F0, 0xF000F0, 0xF000F0, 0xF000F0};
        float su0 = 0.25F, sv0 = 0.5F, su1 = 0.3125F, sv1 = 0.5625F;
        // Tüm yönler x 4 başlangıç köşesi: blok (3,4,5) yüzü, CCW (dışarıdan); UV köşeleri köşe sırasıyla.
        int okAll = 0;
        for (int dir = 0; dir < 6; dir++)
            for (int rot = 0; rot < 4; rot++) {
                FacePacker.Section s = new FacePacker.Section();
                float[] pos = new float[12], uv = new float[8], br = new float[4];
                for (int i = 0; i < 4; i++) {
                    int k = (i + rot) & 3;
                    int sx = k == 1 || k == 2 ? 1 : 0, tx = k >= 2 ? 1 : 0;
                    int[] b = FacePacker.BASE[dir], u = FacePacker.U[dir], v = FacePacker.V[dir];
                    pos[3 * i] = 3 + b[0] + sx * u[0] + tx * v[0];
                    pos[3 * i + 1] = 4 + b[1] + sx * u[1] + tx * v[1];
                    pos[3 * i + 2] = 5 + b[2] + sx * u[2] + tx * v[2];
                    int ab = FacePacker.orientUv(dir, k);  // yön = dir (0-5) olsun
                    uv[2 * i] = (ab >> 1) == 0 ? su0 : su1;
                    uv[2 * i + 1] = (ab & 1) == 0 ? sv0 : sv1;
                    br[i] = 0.6F * shade[dir];
                }
                int r = FacePacker.tryAdd(s, pos, white, br, uv, light, su0, sv0, su1, sv1, 77, 1, shade);
                long q = s.nCompact == 1 ? s.compact[0] : 0;
                boolean ok = r == FacePacker.COMPACT && q == FacePacker.encodeCompact(3, 4, 5, dir, 77, dir, 1, 0, 15, 15,
                        new int[] {2, 2, 2, 2});
                if (ok) okAll++;
                else System.out.println("  yon " + dir + " dondurme " + rot + ": " + r + " " + Long.toHexString(q));
            }
        check(okAll == 24, "v7.1 6 yon x 4 baslangic kosesi tanindi (24/" + okAll + ")");

        // MC UP yüzü (FaceInfo sırası) + vanilla UV; ters sarım = üstteki bloğun alt yüzü.
        FacePacker.Section s = new FacePacker.Section();
        float[] up = {0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 0};
        float[] uvUp = {su0, sv0, su0, sv1, su1, sv1, su1, sv0};
        float[] br = {1, 1, 0.8F, 1};
        int[] lt = {0x500020, 0x500020, 0x500030, 0x500020};  // köşe başına farklı -> geniş
        check(FacePacker.tryAdd(s, up, white, br, uvUp, lt, su0, sv0, su1, sv1, 5, 0, shade) == FacePacker.WIDE
                && s.nWide == 1 && (s.wide[0] >>> 12 & 7) == FacePacker.UP && (s.wide[0] & 0xFFF) == 0, "v7.1 MC ust yuzu (genis paket)");
        float[] down = {1, 1, 0, 1, 1, 1, 0, 1, 1, 0, 1, 0};
        check(FacePacker.tryAdd(s, down, white, new float[] {0.5F, 0.5F, 0.5F, 0.5F}, uvUp, light, su0, sv0, su1, sv1, 5, 0, shade)
                == FacePacker.COMPACT && (s.compact[0] >>> 12 & 7) == FacePacker.DOWN && (s.compact[0] >>> 4 & 15) == 1, "v7.1 ters sarim = ust blogun alt yuzu");
        // Retler
        float[] slab = {0, 0.5F, 0, 0, 0.5F, 1, 1, 0.5F, 1, 1, 0.5F, 0};
        check(FacePacker.tryAdd(s, slab, white, br, uvUp, light, su0, sv0, su1, sv1, 5, 0, shade) == FacePacker.R_SHAPE, "v7.1 yarim blok reddedilir");
        float[] big = {0, 1, 0, 0, 1, 2, 2, 1, 2, 2, 1, 0};
        check(FacePacker.tryAdd(s, big, white, br, uvUp, light, su0, sv0, su1, sv1, 5, 0, shade) == FacePacker.R_SHAPE, "v7.1 2x2 dortgen reddedilir");
        float[] out = {16, 1, 0, 16, 1, 1, 17, 1, 1, 17, 1, 0};
        check(FacePacker.tryAdd(s, out, white, br, uvUp, light, su0, sv0, su1, sv1, 5, 0, shade) == FacePacker.R_SHAPE, "v7.1 bolum disi reddedilir");
        float[] uvHalf = {su0, sv0, su0, sv1, (su0 + su1) / 2, sv1, (su0 + su1) / 2, sv0};
        check(FacePacker.tryAdd(s, up, white, br, uvHalf, light, su0, sv0, su1, sv1, 5, 0, shade) == FacePacker.R_UV, "v7.1 kismi UV reddedilir");
        float[] uvTwist = {su0, sv0, su1, sv1, su0, sv1, su1, sv0};
        check(FacePacker.tryAdd(s, up, white, br, uvTwist, light, su0, sv0, su1, sv1, 5, 0, shade) == FacePacker.R_UV, "v7.1 burkulmus UV reddedilir");
        check(FacePacker.tryAdd(s, up, new int[] {-1, -1, -2, -1}, br, uvUp, light, su0, sv0, su1, sv1, 5, 0, shade) == FacePacker.R_COLOR, "v7.1 kose renkleri farkli reddedilir");
        check(FacePacker.tryAdd(s, up, white, new float[] {0.7F, 1, 1, 1}, uvUp, light, su0, sv0, su1, sv1, 5, 0, shade) == FacePacker.R_AO, "v7.1 ara AO reddedilir");
        check(FacePacker.tryAdd(s, up, white, br, uvUp, new int[] {0x10000F0, 0xF0, 0xF0, 0xF0}, su0, sv0, su1, sv1, 5, 0, shade) == FacePacker.R_LIGHT, "v7.1 255 ustu isik reddedilir");
        check(FacePacker.tryAdd(s, up, white, br, uvUp, light, su0, sv0, su1, sv1, 1 << 15, 0, shade) == FacePacker.R_SPRITE, "v7.1 sprite sinir disi");
        FacePacker.Section p = new FacePacker.Section();
        int accepted = 0;
        for (int i = 0; i < 300; i++) {
            int col = 0xFF000000 | i;
            if (FacePacker.tryAdd(p, up, new int[] {col, col, col, col}, br, uvUp, light, su0, sv0, su1, sv1, 5, 0, shade) > 0) accepted++;
        }
        check(accepted == 256 && p.paletteSize == 256 && p.rejects[-FacePacker.R_PALETTE] == 44, "v7.1 palet 256 renkle sinirli");
        check(s.rejects[0] == 3 && s.rejects[-FacePacker.R_UV] == 2 && s.faces() == 2, "v7.1 ret sayaclari");

        // JNI tamponu: [palet][8 hizalı][kompakt][geniş]
        java.nio.ByteBuffer buf = java.nio.ByteBuffer.allocateDirect(FacePacker.uploadBytes(3, 2, 1));
        int n = FacePacker.writeUpload(buf, new int[] {1, 2, 3}, 3, new long[] {10, 11}, 2, new long[] {20, 21}, 1);
        java.nio.ByteBuffer r = buf.duplicate().order(java.nio.ByteOrder.nativeOrder());
        check(n == 48 && n == buf.capacity() && r.getInt(8) == 3 && r.getLong(16) == 10 && r.getLong(24) == 11
                && r.getLong(32) == 20 && r.getLong(40) == 21, "v7.1 yukleme tamponu yerlesimi");

        // Hız: tahsissiz yol (1M yüz)
        FacePacker.Section h = new FacePacker.Section();
        long t0 = System.nanoTime();
        int got = 0;
        for (int i = 0; i < 1_000_000; i++) {
            if ((i & 4095) == 0) h.reset();
            got += FacePacker.tryAdd(h, up, white, br, uvUp, lt, su0, sv0, su1, sv1, 5, 0, shade) > 0 ? 1 : 0;
        }
        double ns = (System.nanoTime() - t0) / 1e6;
        System.out.printf("     paketleyici: %.0f ns/yuz%n", ns);
        check(got == 1_000_000, "v7.1 1M yuz paketlendi");
    }

    /** v5.0 grafik motoru: algılama, GL sürümü, Java kuralları, JSON okuma; -Dhybridengine.native=<lib> ile native eşleşmesi. */
    private static void gfx(Path dir) throws Exception {
        check(GraphicsBackendDetector.classify("Vulkan", false) == GraphicsBackendDetector.Backend.VULKAN
                && GraphicsBackendDetector.classify("OpenGL", false) == GraphicsBackendDetector.Backend.OPENGL
                && GraphicsBackendDetector.classify("OpenGL", true) == GraphicsBackendDetector.Backend.VULKAN_MOD
                && GraphicsBackendDetector.classify("", false) == GraphicsBackendDetector.Backend.UNKNOWN, "v5.0 algilayici");
        int[] v = GraphicsBackendDetector.parseGlVersion("4.6.0 NVIDIA 551.23");
        int[] es = GraphicsBackendDetector.parseGlVersion("OpenGL ES 3.2 V@0502.0");
        int[] bad = GraphicsBackendDetector.parseGlVersion(null);
        check(v[0] == 4 && v[1] == 6 && es[0] == 3 && es[1] == 2 && bad[0] == 0, "GL surum ayristirma");

        int all = 63;
        var gl46 = new FeatureGate.GlInfo(4, 6, 0, "NVIDIA GeForce RTX 3060/PCIe/SSE2");
        var gl33 = new FeatureGate.GlInfo(3, 3, 0, "Mesa Intel(R) HD Graphics 4000");
        var gl33arb = new FeatureGate.GlInfo(3, 3, FeatureGate.CAP_GL_COPY_IMAGE, "Mesa Intel(R) HD Graphics 4000");
        var soft = new FeatureGate.GlInfo(4, 5, 0, "llvmpipe (LLVM 17.0.6, 256 bits)");
        var zink = new FeatureGate.GlInfo(4, 6, 0, "zink Vulkan 1.3(Adreno (TM) 740)");
        var OGL = GraphicsBackendDetector.Backend.OPENGL;
        check(FeatureGate.fallback(OGL, all, gl46).allowed() == all, "Java kapi: GL 4.6 hepsi acik");
        var r33 = FeatureGate.fallback(OGL, all, gl33);
        check((r33.allowed() & FeatureGate.F_FRAMEGEN) == 0 && (r33.allowed() & FeatureGate.F_HIZ) == 0
                && r33.disabled().size() == 2, "Java kapi: GL 3.3 kare uretimi + Hi-Z kapali");
        check((FeatureGate.fallback(OGL, all, gl33arb).allowed() & FeatureGate.F_FRAMEGEN) != 0, "Java kapi: ARB_copy_image kare uretimine yeter");
        check((FeatureGate.fallback(OGL, all, soft).allowed() & FeatureGate.F_HIZ) == 0, "Java kapi: yazilim cizici");
        check(FeatureGate.fallback(OGL, all, zink).detail().equals("Zink"), "Java kapi: Zink");
        var vk = FeatureGate.fallback(GraphicsBackendDetector.Backend.VULKAN, all, FeatureGate.GlInfo.NONE);
        check((vk.allowed() & (FeatureGate.F_FRAMEGEN | FeatureGate.F_HIZ)) == 0 && (vk.allowed() & FeatureGate.F_RENDER_SCALE) != 0,
                "Java kapi: Vulkan render olcegi acik, kare uretimi/Hi-Z yok");
        var vm = FeatureGate.fallback(GraphicsBackendDetector.Backend.VULKAN_MOD, all, FeatureGate.GlInfo.NONE);
        check(vm.allowed() == (FeatureGate.F_PLAYER_CULL | FeatureGate.F_ZOOM) && vm.json().contains("\"detail\":\"VulkanMod\""), "Java kapi: VulkanMod");
        check(Json.field(vm.json(), "backend").equals("Vulkan") && Json.strings(vm.json(), "disabled").size() == 4
                && Json.strings("{\"disabled\":[\"a\\\"b\",\"\\u00e7\"]}", "disabled").equals(java.util.List.of("a\"b", "\u00e7")), "json okuma");

        // v6.0 Android kapisi: yalnizca kapatir, masaustunde dokunmaz
        var desk = new MobileGate.Profile(false, "", "", false);
        check(MobileGate.restrict(FeatureGate.fallback(OGL, all, gl46), OGL, desk).allowed() == all, "mobil kapi: masaustu degismez");
        var gl4es = new MobileGate.Profile(true, "nggl4es", "adreno", false);
        var mg = MobileGate.restrict(FeatureGate.fallback(OGL, all, gl46), OGL, gl4es);
        check(mg.allowed() == (FeatureGate.F_PLAYER_CULL | FeatureGate.F_ZOOM) && mg.json().contains("\"mobile\":true")
                && mg.json().contains("\"allowed\":" + mg.allowed()), "mobil kapi: GL4ES'te yalniz culling + zoom");
        var mz = MobileGate.restrict(FeatureGate.fallback(OGL, all, zink), OGL, new MobileGate.Profile(true, "zink", "mali", false));
        check((mz.allowed() & FeatureGate.F_RENDER_SCALE) != 0 && (mz.allowed() & (FeatureGate.F_HIZ | FeatureGate.F_FRAMEGEN)) == 0, "mobil kapi: Zink'te olcek acik, Hi-Z/kare uretimi kapali");
        var mv = MobileGate.restrict(vk, GraphicsBackendDetector.Backend.VULKAN, new MobileGate.Profile(true, "vulkan", "adreno", false));
        check((mv.allowed() & FeatureGate.F_RENDER_SCALE) != 0, "mobil kapi: yerel Vulkan'da olcek acik");
        var ms = MobileGate.restrict(FeatureGate.fallback(OGL, all, gl46), OGL, new MobileGate.Profile(true, "zink", "adreno", true));
        check(ms.allowed() == 0 && ms.disabled().stream().anyMatch(w -> w.contains("guvenli mod")), "mobil kapi: guvenli modda motor ozellikleri kapali");

        java.util.Properties rp = new java.util.Properties();
        check(RenderProps.parse(rp).equals(RenderProps.OFF) && RenderProps.load(dir.resolve("yok")).equals(RenderProps.OFF), "render ayari yokken olcek %100");
        rp.setProperty("render.scale", " 50 ");
        rp.setProperty("render.cas", "false");
        rp.setProperty("render.casSharpness", "7");
        check(RenderProps.parse(rp).equals(new RenderProps(50, false, 1f)) && RenderProps.parse(rp).scaled(1281) == 641 && RenderProps.parse(rp).scaled(1) == 1, "render ayari okunur, sinirlanir");
        rp.setProperty("render.scale", "1");
        rp.setProperty("render.casSharpness", "NaN");
        check(RenderProps.parse(rp).percent() == 5 && RenderProps.parse(rp).sharpness() == 0.6f, "render ayari alt sinir ve NaN");
        rp.setProperty("render.scale", "bozuk");
        check(RenderProps.parse(rp).percent() == 100, "bozuk olcek %100");

        SafeNetTest.run(CoreTest::check);
        FairPlayTest.run(CoreTest::check);  // v6.3

        String lib = System.getProperty("hybridengine.native");
        if (lib == null) return;
        System.load(lib);
        java.nio.ByteBuffer out = java.nio.ByteBuffer.allocateDirect(8192);
        Object[][] cases = {{OGL, gl46}, {OGL, gl33}, {OGL, gl33arb}, {OGL, soft}, {OGL, zink},
                {GraphicsBackendDetector.Backend.VULKAN, FeatureGate.GlInfo.NONE}, {GraphicsBackendDetector.Backend.VULKAN_MOD, FeatureGate.GlInfo.NONE}};
        for (Object[] c : cases) {
            var b = (GraphicsBackendDetector.Backend) c[0];
            var g = (FeatureGate.GlInfo) c[1];
            int n = com.hybridengine.NativeBridge.gfxSelect(b.code, all, g.major(), g.minor(), g.extra(), g.renderer(), "", false, out);
            check(n == FeatureGate.fallback(b, all, g).allowed(), "native = Java kapi: " + b + " " + g.renderer());
        }
        int n = com.hybridengine.NativeBridge.gfxSelect(2, all, 0, 0, 0, "", "llvmpipe", true, out);
        byte[] raw = new byte[256];
        out.get(0, raw);
        String head = new String(raw, java.nio.charset.StandardCharsets.UTF_8);
        check(n >= 0 && head.startsWith("{\"backend\":\"Vulkan\""), "native Vulkan + gercek yoklama (" + Integer.toHexString(n) + ")");
    }
}
