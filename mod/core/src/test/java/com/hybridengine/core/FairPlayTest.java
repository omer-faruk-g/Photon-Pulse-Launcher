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
    }
}
