package com.hybridengine.core;

import java.net.http.HttpResponse;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.HexFormat;
import java.util.List;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CompletionStage;
import java.util.concurrent.Flow;

/**
 * v6.2 ağ girdisi duvarları (Minecraft'sız, yalnızca JDK): sınırlı yanıt gövdesi, PNG boyutunu çözmeden okuma ve
 * içerik adresli doğrulama. PPL arkadaş sunucusu (hub) kötü niyetli ya da bozuk olsa bile istemci belleğini
 * tüketemez, dev boyutlu PNG ile (sıkıştırma bombası) doku ayırtamaz, istenen özetten başka bir skin veremez.
 */
public final class SafeNet {
    private SafeNet() {}

    public static final int MAX_SKIN_PNG = 64 * 1024;

    /** En çok {@code max} bayt toplar; aşılırsa (ya da Content-Length büyükse) akışı keser ve {@code null} verir. */
    public static HttpResponse.BodyHandler<byte[]> limited(int max) {
        return info -> {
            long declared = info.headers().firstValueAsLong("content-length").orElse(-1L);
            if (declared > max) return HttpResponse.BodySubscribers.replacing(null);
            return new Limited(max);
        };
    }

    /** Sınırlı gövde UTF-8 metin olarak ({@code null}: sınır aşıldı). */
    public static HttpResponse.BodyHandler<String> limitedString(int max) {
        return info -> HttpResponse.BodySubscribers.mapping(limited(max).apply(info),
                b -> b == null ? null : new String(b, StandardCharsets.UTF_8));
    }

    static final class Limited implements HttpResponse.BodySubscriber<byte[]> {
        private final int max;
        private final List<ByteBuffer> parts = new ArrayList<>();
        private final CompletableFuture<byte[]> result = new CompletableFuture<>();
        private Flow.Subscription sub;
        private long size;

        Limited(int max) { this.max = max; }

        @Override public CompletionStage<byte[]> getBody() { return result; }

        @Override public void onSubscribe(Flow.Subscription s) {
            sub = s;
            s.request(Long.MAX_VALUE);
        }

        @Override public void onNext(List<ByteBuffer> items) {
            if (result.isDone()) return;
            for (ByteBuffer b : items) {
                size += b.remaining();
                if (size > max) {
                    parts.clear();
                    result.complete(null);
                    if (sub != null) sub.cancel();
                    return;
                }
                parts.add(b);
            }
        }

        @Override public void onError(Throwable t) { result.completeExceptionally(t); }

        @Override public void onComplete() {
            if (result.isDone()) return;
            byte[] out = new byte[(int) size];
            int at = 0;
            for (ByteBuffer b : parts) {
                int n = b.remaining();
                b.get(out, at, n);
                at += n;
            }
            result.complete(out);
        }
    }

    /** PNG imzası + IHDR'den {genişlik, yükseklik}; PNG değilse {@code null}. Görüntü çözülmez. */
    public static int[] pngSize(byte[] png) {
        if (png == null || png.length < 33) return null;
        byte[] sig = {(byte) 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
        for (int i = 0; i < 8; i++) if (png[i] != sig[i]) return null;
        if (png[12] != 'I' || png[13] != 'H' || png[14] != 'D' || png[15] != 'R') return null;
        return new int[] {be32(png, 16), be32(png, 20)};
    }

    private static int be32(byte[] b, int o) {
        return (b[o] & 255) << 24 | (b[o + 1] & 255) << 16 | (b[o + 2] & 255) << 8 | (b[o + 3] & 255);
    }

    public static String sha256Hex(byte[] data) {
        try {
            return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(data));
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    /** Hub'dan gelen skin: en çok 64 KB, 64x64 (ya da eski 64x32) PNG ve içeriğin SHA-256'sı istenen adla aynı. */
    public static boolean safeSkinPng(byte[] png, String expectedSha256) {
        if (png == null || png.length > MAX_SKIN_PNG || expectedSha256 == null) return false;
        int[] wh = pngSize(png);
        if (wh == null || wh[0] != 64 || (wh[1] != 64 && wh[1] != 32)) return false;
        return sha256Hex(png).equals(expectedSha256);
    }
}
