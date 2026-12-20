package com.hybridengine.core;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;

/**
 * v6.3 Fair-Play el sıkışması: sunucu 16 baytlık rastgele bir nonce gönderir, istemci mod listesini ve
 * hybridengine.jar SHA-256'sını nonce ile HMAC-SHA256 imzalayarak geri yollar.
 *
 * DÜRÜST SINIR: anahtar nonce'tur (gizli değildir). İmza yalnızca paketin yolda bozulmadığını ve başka bir bağlantının
 * yanıtının tekrar oynatılmadığını gösterir; istemcinin doğru söylediğini KANITLAMAZ. Değiştirilmiş bir istemci sahte
 * liste gönderebilir. Fair-Play bu yüzden caydırıcıdır, kusursuz hile önleyici değildir.
 */
public final class FairPlayProof {
    public static final int NONCE_BYTES = 16;
    public static final int MAX_MODS = 1024;
    private static final SecureRandom RNG = new SecureRandom();

    private FairPlayProof() {}

    public static byte[] nonce() {
        byte[] n = new byte[NONCE_BYTES];
        RNG.nextBytes(n);
        return n;
    }

    /** Sıralı, satır başına bir kimlik + son satırda jar özeti: iki taraf aynı baytları imzalar. */
    public static String canonical(List<String> modIds, String jarSha256) {
        List<String> ids = new ArrayList<>(modIds.size() > MAX_MODS ? modIds.subList(0, MAX_MODS) : modIds);
        Collections.sort(ids);
        return String.join("\n", ids) + "\njar:" + jarSha256;
    }

    /**
     * v7.7: damgalı kanonik liste. Satır başına "kimlik<TAB>damga" (damga boş olabilir), kimliğe göre sıralı, son satır
     * jar özeti. Sekme karakteri eski (damgasız) biçimden ayırır.
     */
    public static String canonicalStamped(List<FairPlayStamps.ReportMod> mods, String jarSha256) {
        List<FairPlayStamps.ReportMod> ms = new ArrayList<>(mods.size() > MAX_MODS ? mods.subList(0, MAX_MODS) : mods);
        ms.sort((a, b) -> a.id().compareTo(b.id()));
        // Paket sınırı (32 KB): sığmazsa sondaki modların damgası boş gönderilir (kimlikleri yine gider, sorulmazlar).
        int budget = MAX_PACKET_CHARS - 4 - jarSha256.length();
        for (FairPlayStamps.ReportMod m : ms) budget -= m.id().length() + 2;
        StringBuilder sb = new StringBuilder();
        for (FairPlayStamps.ReportMod m : ms) {
            String hex = m.stamp() == null ? "" : m.stamp().hex();
            if (hex.length() > budget) hex = "";
            budget -= hex.length();
            sb.append(m.id()).append('\t').append(hex).append('\n');
        }
        return sb.append("jar:").append(jarSha256).toString();
    }

    /** İstemciden sunucuya özel paketin güvenli üst sınırı (vanilya 32767 bayt; MAC ve uzunluk önekleri için pay). */
    public static final int MAX_PACKET_CHARS = 32_000;

    public static byte[] sign(byte[] nonce, String canonical) {
        try {
            Mac mac = Mac.getInstance("HmacSHA256");
            mac.init(new SecretKeySpec(nonce, "HmacSHA256"));
            return mac.doFinal(canonical.getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            throw new IllegalStateException("HmacSHA256 yok", e);
        }
    }

    /**
     * v6.4: istemci yalnızca tam 16 baytlık nonce'u imzalar. Kötü niyetli bir sunucunun boş ya da dev nonce ile
     * imzalayıcıyı istisnaya düşürmesi (bağlantı iş parçacığında çökme) engellenir.
     */
    public static boolean validNonce(byte[] nonce) { return nonce != null && nonce.length == NONCE_BYTES; }

    public static boolean verify(byte[] nonce, String canonical, byte[] mac) {
        return mac != null && nonce != null && nonce.length == NONCE_BYTES && MessageDigest.isEqual(sign(nonce, canonical), mac);
    }
}
