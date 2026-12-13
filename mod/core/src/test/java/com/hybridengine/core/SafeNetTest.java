package com.hybridengine.core;

import java.nio.ByteBuffer;
import java.util.List;
import java.util.concurrent.Flow;
import java.util.function.BiConsumer;

/** v6.2 negatif testler: sınırı aşan gövde, sahte/dev PNG, özeti tutmayan skin. CoreTest çağırır, ayrıca tek başına koşar. */
final class SafeNetTest {
    private SafeNetTest() {}

    static byte[] png(int w, int h, int extra) {
        byte[] b = new byte[33 + extra];
        byte[] sig = {(byte) 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
        System.arraycopy(sig, 0, b, 0, sig.length);
        ByteBuffer.wrap(b, 16, 8).putInt(w).putInt(h);
        return b;
    }

    static byte[] feed(int max, int... chunks) throws Exception {
        SafeNet.Limited l = new SafeNet.Limited(max);
        boolean[] cancelled = {false};
        l.onSubscribe(new Flow.Subscription() {
            public void request(long n) {}
            public void cancel() { cancelled[0] = true; }
        });
        for (int c : chunks) l.onNext(List.of(ByteBuffer.allocate(c)));
        l.onComplete();
        byte[] out = l.getBody().toCompletableFuture().get();
        if (out == null && !cancelled[0]) throw new AssertionError("sinir asildi ama akis kesilmedi");
        return out;
    }

    static void run(BiConsumer<Boolean, String> check) throws Exception {
        check.accept(feed(100, 40, 60) != null && feed(100, 40, 60).length == 100, "guvenli ag: sinirda govde kabul");
        check.accept(feed(100, 40, 61) == null, "guvenli ag: sinir asan govde reddedildi (bellek tuketme yok)");
        byte[] ok = png(64, 64, 10);
        String sha = SafeNet.sha256Hex(ok);
        check.accept(SafeNet.safeSkinPng(ok, sha) && SafeNet.safeSkinPng(png(64, 32, 0), SafeNet.sha256Hex(png(64, 32, 0))), "guvenli ag: 64x64 skin kabul");
        check.accept(!SafeNet.safeSkinPng(png(30000, 30000, 10), SafeNet.sha256Hex(png(30000, 30000, 10))), "guvenli ag: dev boyutlu PNG (bomba) reddedildi");
        check.accept(!SafeNet.safeSkinPng(ok, "0".repeat(64)), "guvenli ag: ozeti tutmayan skin reddedildi");
        byte[] notPng = ok.clone();
        notPng[1] = 'X';
        check.accept(!SafeNet.safeSkinPng(notPng, SafeNet.sha256Hex(notPng)) && SafeNet.pngSize(new byte[5]) == null, "guvenli ag: PNG olmayan veri reddedildi");
        check.accept(!SafeNet.safeSkinPng(png(64, 64, SafeNet.MAX_SKIN_PNG), null), "guvenli ag: 64 KB ustu reddedildi");
    }

    public static void main(String[] args) throws Exception {
        int[] fail = {0};
        run((ok, what) -> {
            System.out.println((ok ? "OK   " : "HATA ") + what);
            if (!ok) fail[0]++;
        });
        System.out.println(fail[0] == 0 ? "SafeNetTest: tum testler gecti" : "SafeNetTest: " + fail[0] + " hata");
        if (fail[0] != 0) System.exit(1);
    }
}
