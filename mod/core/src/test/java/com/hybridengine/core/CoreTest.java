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
        System.out.println("core: " + (fail == 0 ? "tum testler gecti" : "BASARISIZ") + " (" + fail + " hata)");
        System.exit(fail == 0 ? 0 : 1);
    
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
