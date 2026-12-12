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
        check(Adapters.forVersion("1.21.5").isEmpty() && Adapters.forVersion("1.21.10").isEmpty() && Adapters.forVersion("26.40").isEmpty()
                && Adapters.forVersion("26.3").isEmpty(), "desteklenmeyen surumler");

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

        check(Json.q("a\"b\\c\n").equals("\"a\\\"b\\\\c\\n\"") && Json.num(1.5).equals("1.500") && Json.num(Double.NaN).equals("0"), "json");
        check(CoreConfig.validCommand("/hub") && !CoreConfig.validCommand("hub") && !CoreConfig.validCommand("/ x"), "komut dogrulama");
        System.out.println("core: " + (fail == 0 ? "tum testler gecti" : "BASARISIZ") + " (" + fail + " hata)");
        System.exit(fail == 0 ? 0 : 1);
    }
}
