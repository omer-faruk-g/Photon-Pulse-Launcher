package com.hybridengine.core;

import java.util.List;
import java.util.function.BiConsumer;

/** v6.3 PPL Fair-Play: engel listesi, el sıkışma imzası, hareket/menzil denetimi. CoreTest çağırır. */
final class FairPlayTest {
    private FairPlayTest() {}

    static void run(BiConsumer<Boolean, String> check) {
        FairPlayPolicy p = FairPlayPolicy.load();
        check.accept(p.entries().size() >= 20, "fairplay: engel listesi kaynaktan okunur (" + p.entries().size() + ")");
        List<String> clean = List.of("fabricloader", "minecraft", "fabric-api", "sodium", "hybridengine", "iris", "modmenu",
                "reach-entity-attributes", "despawn-tweaker", "lambdynlights", "xaerominimap", "fly-speed-tweak");
        check.accept(p.blocked(clean).isEmpty(), "fairplay: temiz mod listesi izinli (benzer adlar yanlis alarm vermez)");
        List<String> b = p.blocked(List.of("sodium", "meteor-client", "advanced-xray-fabric", "Wurst"));
        check.accept(b.size() == 3 && b.get(0).startsWith("Meteor Client") && b.get(1).startsWith("X-Ray") && b.get(2).startsWith("Wurst"),
                "fairplay: Meteor, X-Ray, Wurst engellenir " + b);
        check.accept(p.blocked(List.of("my-killaura-addon")).size() == 1 && p.blocked(List.of("cool_esp")).size() == 1,
                "fairplay: parca eslesmesi (killaura, esp sozcugu)");
        check.accept(FairPlayPolicy.rejectMessage(List.of("Wurst (wurst)")).contains("şu modları kapat: Wurst (wurst)"),
                "fairplay: ret mesaji mod adini soyler");

        byte[] n = FairPlayProof.nonce(), n2 = FairPlayProof.nonce();
        String c = FairPlayProof.canonical(List.of("sodium", "hybridengine"), "ab12");
        check.accept(c.equals("hybridengine\nsodium\njar:ab12"), "fairplay: kanonik liste sirali");
        byte[] mac = FairPlayProof.sign(n, c);
        check.accept(FairPlayProof.verify(n, c, mac), "fairplay: imza dogrulanir");
        check.accept(!FairPlayProof.verify(n2, c, mac), "fairplay: baska baglantinin nonce'u (tekrar oynatma) reddedilir");
        check.accept(!FairPlayProof.verify(n, c + "x", mac) && !FairPlayProof.verify(n, c, null), "fairplay: bozulan liste reddedilir");

        // v6.4 negatif: kötü niyetli sunucu nonce'u, konuktan gelen biçim dışı liste, nonce defteri sınırı, NaN hareket.
        check.accept(FairPlayProof.validNonce(n) && !FairPlayProof.validNonce(null) && !FairPlayProof.validNonce(new byte[0])
                && !FairPlayProof.validNonce(new byte[64]), "fairplay: yalniz 16 baytlik nonce imzalanir");
        String c64 = FairPlayProof.canonical(List.of("sodium", "hybridengine"), "ab".repeat(32));
        check.accept(FairPlayPolicy.parseReport(c64) != null && FairPlayPolicy.parseReport(c64).equals(List.of("hybridengine", "sodium")),
                "fairplay: kanonik liste ayristirilir");
        String sha = "0123456789abcdef".repeat(4);
        check.accept(FairPlayPolicy.parseReport("sodium\njar:" + sha) != null && FairPlayPolicy.parseReport("sodium\njar:") != null,
                "fairplay: jar ozeti bos ya da 64 hex");
        StringBuilder many = new StringBuilder();
        for (int i = 0; i < FairPlayProof.MAX_MODS + 1; i++) many.append(String.format("m%05d\n", i));
        String[] bad = {null, "", "jar:", "sodium", "sodium\njar:xyz", "Sodium\njar:", "sod\u001b[31mium\njar:", "a\rb\njar:",
                "sodium\nsodium\njar:", "zeta\nalpha\njar:", "x".repeat(65) + "\njar:", "sodium\njar:" + sha + "\nfazla",
                many + "jar:", "../../x\njar:"};
        boolean allBad = true;
        for (String x : bad) allBad &= FairPlayPolicy.parseReport(x) == null;
        check.accept(allBad, "fairplay: bicim disi / kontrol karakterli / 1024+ modlu / sirasiz liste reddedilir");
        NonceBook book = new NonceBook();
        for (int i = 0; i < 1000; i++) book.put("u" + i, n, 1000);
        check.accept(book.size() == NonceBook.CAPACITY && book.take("u0", 1000) == null && book.take("u999", 1000) != null,
                "fairplay: nonce defteri sinirli (en eski duser)");
        book.put("x", n, 0);
        check.accept(book.take("x", NonceBook.TTL_MS + 1) == null, "fairplay: suresi gecen nonce kabul edilmez");
        book.put("y", n, 0);
        check.accept(book.take("y", 1) != null && book.take("y", 2) == null, "fairplay: nonce tek kullanimlik");
        MoveCheck nan = new MoveCheck();
        nan.tick(new MoveCheck.Tick(Double.NaN, 0, 0, true, false, 0.1, false, false));
        MoveCheck.Result nr = MoveCheck.Result.OK;
        for (int i = 0; i < 40 && nr == MoveCheck.Result.OK; i++) nr = nan.tick(new MoveCheck.Tick(1.2, 0, 0, true, false, 0.1, false, false));
        check.accept(nr == MoveCheck.Result.SETBACK, "fairplay: NaN hareket denetimi susturamaz");

        // Hareket: normal koşu ve zıplama geçer, hız hilesi ve süzülme yakalanır, ışınlanma/muafiyet sayılmaz.
        MoveCheck m = new MoveCheck();
        MoveCheck.Result r = MoveCheck.Result.OK;
        for (int i = 0; i < 200 && r == MoveCheck.Result.OK; i++) {
            boolean ground = i % 12 < 2;
            double dy = ground ? 0 : (i % 12 < 7 ? 0.2 : -0.2);
            r = m.tick(new MoveCheck.Tick(0.28, dy, 0.0, ground, false, 0.13, false, false));
        }
        check.accept(r == MoveCheck.Result.OK, "fairplay: kosarak ziplama gecer");
        m = new MoveCheck();
        r = MoveCheck.Result.OK;
        for (int i = 0; i < 40 && r == MoveCheck.Result.OK; i++) r = m.tick(new MoveCheck.Tick(1.2, 0, 0, true, false, 0.1, false, false));
        check.accept(r == MoveCheck.Result.SETBACK, "fairplay: hiz hilesi geri cekilir");
        for (int k = 0; k < 2; k++) {
            r = MoveCheck.Result.OK;
            for (int i = 0; i < 40 && r == MoveCheck.Result.OK; i++) r = m.tick(new MoveCheck.Tick(1.2, 0, 0, true, false, 0.1, false, false));
        }
        check.accept(r == MoveCheck.Result.KICK, "fairplay: 3 ihlalde atilir");
        m = new MoveCheck();
        r = MoveCheck.Result.OK;
        for (int i = 0; i < 80 && r == MoveCheck.Result.OK; i++) r = m.tick(new MoveCheck.Tick(0.1, 0.0, 0, false, false, 0.1, false, false));
        check.accept(r == MoveCheck.Result.SETBACK, "fairplay: havada suzulme (ucma) yakalanir");
        m = new MoveCheck();
        r = MoveCheck.Result.OK;
        for (int i = 0; i < 80 && r == MoveCheck.Result.OK; i++) r = m.tick(new MoveCheck.Tick(0.3, -0.5, 0, false, false, 0.1, false, false));
        check.accept(r == MoveCheck.Result.OK, "fairplay: yuksekten dusmek ucma sayilmaz");
        m = new MoveCheck();
        r = MoveCheck.Result.OK;
        for (int i = 0; i < 80 && r == MoveCheck.Result.OK; i++) r = m.tick(new MoveCheck.Tick(1.5, 0.0, 0, false, true, 0.1, false, false));
        check.accept(r == MoveCheck.Result.OK && m.tick(new MoveCheck.Tick(200, 0, 0, true, false, 0.1, false, false)) == MoveCheck.Result.OK,
                "fairplay: elytra/binek muaf, isinlanma sayilmaz");
        m = new MoveCheck();
        r = MoveCheck.Result.OK;
        for (int i = 0; i < 60 && r == MoveCheck.Result.OK; i++) r = m.tick(new MoveCheck.Tick(0.9, 0, 0, true, false, 0.1, true, false));
        check.accept(r == MoveCheck.Result.OK, "fairplay: buzda hizli kosma gecer");
        check.accept(m.reach(3.5, false) && !m.reach(4.5, false) && m.reach(6, true), "fairplay: vurus menzili 3 + 0,9 pay");
        try {
            stamps(check);
        } catch (Exception e) {
            check.accept(false, "fairplay damga: istisna " + e);
        }
    }

    /** Sahte bir mod jar'ı: verilen kimlik + dosya adı, içerik tohumdan türetilen n sınıf. */
    private static java.nio.file.Path fakeMod(java.nio.file.Path dir, String file, String id, String pkg, int seed, int n) throws Exception {
        java.nio.file.Path p = dir.resolve(file);
        try (var z = new java.util.zip.ZipOutputStream(java.nio.file.Files.newOutputStream(p))) {
            z.putNextEntry(new java.util.zip.ZipEntry("fabric.mod.json"));
            z.write(("{\"id\":\"" + id + "\",\"name\":\"" + id + "\"}").getBytes());
            z.putNextEntry(new java.util.zip.ZipEntry("META-INF/MANIFEST.MF"));
            z.write(("Manifest-Version: 1.0\nCreated: " + id + "\n").getBytes());
            java.util.Random r = new java.util.Random(seed);
            for (int i = 0; i < n; i++) {
                byte[] b = new byte[200 + r.nextInt(3000)];
                r.nextBytes(b);
                z.putNextEntry(new java.util.zip.ZipEntry(pkg + "/C" + i + ".class"));
                z.write(b);
            }
        }
        return p;
    }

    private static void stamps(BiConsumer<Boolean, String> check) throws Exception {
        java.nio.file.Path dir = java.nio.file.Files.createTempDirectory("pplfp");
        ModStamp wurst = ModStamp.of(fakeMod(dir, "Wurst-Client-v7.jar", "wurst", "net/wurstclient", 7, 300));
        ModStamp renamed = ModStamp.of(fakeMod(dir, "optifine-lite.jar", "sodium-extra-fix", "a/b/c", 7, 300));
        ModStamp tweaked = ModStamp.of(fakeMod(dir, "x.jar", "zzz", "net/wurstclient", 7, 310));  // 10 sınıf eklenmiş
        ModStamp other = ModStamp.of(fakeMod(dir, "lithium.jar", "lithium", "me/jellysquid", 99, 300));
        check.accept(wurst.size() == ModStamp.K && wurst.usable(), "damga: " + ModStamp.K + " anahtar");
        check.accept(wurst.equals(renamed), "damga: kimlik, ad, jar adi ve paket yolu degisse de damga ayni");
        check.accept(wurst.sameAs(tweaked) && tweaked.similarity(wurst) >= ModStamp.SAME_THRESHOLD,
                "damga: birkac dosya eklenince yine ayni mod (" + wurst.similarity(tweaked) + ")");
        check.accept(!wurst.sameAs(other) && wurst.similarity(other) < 0.2, "damga: farkli mod eslesmez");
        check.accept(ModStamp.parse(wurst.hex()).equals(wurst) && wurst.hex().length() == ModStamp.K * 8, "damga: metin gidip gelir");
        boolean badParse = ModStamp.parse("xyz") == null && ModStamp.parse("0".repeat(8 * (ModStamp.K + 1))) == null
                && ModStamp.parse("00000002" + "00000001") == null && ModStamp.parse("ABCDEF01") == null;
        check.accept(badParse, "damga: bicim disi metin reddedilir");
        ModStamp tiny = ModStamp.of(fakeMod(dir, "t.jar", "tiny", "t", 1, 2));
        check.accept(!tiny.usable() && !tiny.sameAs(tiny), "damga: 4'ten az dosyali mod karar disi");

        // Defter: "Hile mi?" cevabı kaydedilir, adı değişmiş mod da tanınır; temiz cevap tekrar sorulmaz.
        FairPlayStamps book = FairPlayStamps.parse("hile|Wurst|" + wurst.hex() + "\nbozuk satir\ntemiz|Lithium|" + other.hex() + "\n");
        check.accept(book.entries().size() == 2, "defter: gecerli satirlar okunur, bozuk atlanir");
        check.accept(book.judge(renamed).verdict() == FairPlayStamps.Verdict.CHEAT && book.judge(renamed).name().equals("Wurst"),
                "defter: yeniden adlandirilmis hile tanınır");
        check.accept(book.judge(other).verdict() == FairPlayStamps.Verdict.CLEAN, "defter: temiz damga");
        check.accept(FairPlayStamps.parse(book.serialize()).entries().size() == 2, "defter: yazilip okunur");
        book.record(false, "Aslinda temiz", tweaked);
        check.accept(book.entries().size() == 2 && book.judge(wurst).verdict() == FairPlayStamps.Verdict.CLEAN,
                "defter: yeni karar ayni modun eski kararinin yerini alir");
        check.accept(FairPlayStamps.cleanName("a|b\nc\u001b") .equals("abc"), "defter: ad temizlenir");

        // Toplu karar: engel listesi + damga + dünya sahibinin kendi modları.
        FairPlayPolicy pol = FairPlayPolicy.load();
        FairPlayStamps b2 = FairPlayStamps.parse("hile|Wurst|" + wurst.hex() + "\n");
        var mods = List.of(new FairPlayStamps.ReportMod("sodium-extra-fix", renamed), new FairPlayStamps.ReportMod("lithium", other),
                new FairPlayStamps.ReportMod("hybridengine", other));
        var d = FairPlayStamps.decide(mods, b2, pol, List.of(other));
        check.accept(d.ban().size() == 1 && d.ban().get(0).equals("Wurst (sodium-extra-fix)") && d.ask().isEmpty() && d.reject().isEmpty(),
                "karar: adi degistirilmis hile -> ban, dunya sahibinde de olan mod sorulmaz " + d);
        d = FairPlayStamps.decide(List.of(new FairPlayStamps.ReportMod("lithium", other)), new FairPlayStamps(), pol, List.of());
        check.accept(d.ask().size() == 1 && d.ban().isEmpty(), "karar: bilinmeyen mod -> dunya sahibine sorulur");
        d = FairPlayStamps.decide(List.of(new FairPlayStamps.ReportMod("meteor-client", wurst)), new FairPlayStamps(), pol, List.of());
        check.accept(d.reject().size() == 1 && d.learn().size() == 1 && d.ban().isEmpty(), "karar: engel listesindeki kimlik reddedilir, damgasi ogrenilir");
        d = FairPlayStamps.decide(List.of(new FairPlayStamps.ReportMod("tiny", tiny), new FairPlayStamps.ReportMod("x", null)), b2, pol, List.of());
        check.accept(d.ask().isEmpty() && d.ban().isEmpty(), "karar: damgasiz/kucuk mod sorulmaz");
        d = FairPlayStamps.decide(List.of(new FairPlayStamps.ReportMod("w", renamed)), b2, pol, List.of(wurst));
        check.accept(d.ban().isEmpty(), "karar: dunya sahibinin kendi modu ise ban yok");

        // Damgalı el sıkışma: sıralı, imzalı, ayrıştırılır; eski biçim ve bozuk damga reddedilir; 32 KB sınırı.
        String c = FairPlayProof.canonicalStamped(mods, "ab".repeat(32));
        var parsed = FairPlayPolicy.parseStampedReport(c);
        check.accept(parsed != null && parsed.size() == 3 && parsed.get(0).id().equals("hybridengine") && renamed.equals(parsed.get(2).stamp()),
                "el sikisma: damgali liste ayristirilir");
        check.accept(FairPlayPolicy.parseStampedReport("sodium\njar:") == null && FairPlayPolicy.parseStampedReport("sodium\tzz\njar:") == null
                && FairPlayPolicy.parseStampedReport("a\t\tx\njar:") == null && FairPlayPolicy.parseStampedReport("sodium\t\njar:") != null,
                "el sikisma: eski bicim / bozuk damga reddedilir, bos damga olur");
        List<FairPlayStamps.ReportMod> many = new java.util.ArrayList<>();
        for (int i = 0; i < 1000; i++) many.add(new FairPlayStamps.ReportMod(String.format("mod-number-%04d", i), wurst));
        String big = FairPlayProof.canonicalStamped(many, "ab".repeat(32));
        check.accept(big.length() <= FairPlayProof.MAX_PACKET_CHARS && FairPlayPolicy.parseStampedReport(big) != null
                && FairPlayPolicy.parseStampedReport(big).size() == 1000, "el sikisma: 1000 mod 32 KB pakete sigar (" + big.length() + ")");
        check.accept(FairPlayStamps.loadBuiltin() != null, "defter: yerlesik liste okunur");
    }
}
