package com.hybridengine.core;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Enumeration;
import java.util.List;
import java.util.Locale;
import java.util.TreeSet;
import java.util.stream.Stream;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * v7.7 PPL Fair-Play hile damgası: bir modun ADINDAN değil İÇERİĞİNDEN çıkan parmak izi.
 *
 * Mod içindeki her dosya (sınıflar, dokular, mixin ayarları...) için CRC32 + boyut bir 32 bitlik anahtara çevrilir;
 * en küçük K anahtar damgadır ("bottom-k MinHash"). Dosya YOLU anahtara girmez ve fabric.mod.json, quilt.mod.json,
 * META-INF/MANIFEST.MF, imza dosyaları ile iç içe .jar'lar sayılmaz. Bu yüzden biri modun kimliğini, adını, jar
 * dosyasının adını ya da klasör düzenini değiştirse de damga aynı kalır. Birkaç dosya eklemek/silmek de damgayı
 * bozmaz: iki damganın benzerliği (Jaccard tahmini) SAME_THRESHOLD üstündeyse aynı mod sayılır.
 *
 * DÜRÜST SINIR: sınıfları yeniden derleyen ya da paket adlarını karıştıran (obfuscation) biri her dosyanın baytını
 * değiştirir; damga da değişir. Değiştirilmiş bir istemci yalan damga da gönderebilir (FairPlayProof'taki sınır).
 * Damga yaygın "yeniden adlandır ve gir" kaçağını kapatır; kusursuz hile önleyici değildir.
 */
public final class ModStamp {
    /**
     * Damgadaki anahtar sayısı. 8 x 8 hex = 64 karakter. Minecraft istemciden sunucuya özel paketi 32 KB ile sınırlar;
     * bu boyutla ~400 modluk liste tek pakete sığar (fazlası için FairPlayProof.canonicalStamped damgaları kırpar).
     */
    public static final int K = 8;
    /** İki damganın aynı mod sayılması için gereken en düşük benzerlik. */
    public static final double SAME_THRESHOLD = 0.6;
    /** Bu kadardan az dosyalı modlar (ör. tek sınıflı küçük yamalar) damgalanmaz: yanlış eşleşme riski yüksek. */
    public static final int MIN_FILES = 4;

    private final long[] keys;  // artan sırada, tekrarsız, en çok K

    private ModStamp(long[] keys) { this.keys = keys; }

    public long[] keys() { return keys.clone(); }

    public int size() { return keys.length; }

    /** Yeterli dosyası olan (karar verilebilir) damga mı? */
    public boolean usable() { return keys.length >= MIN_FILES; }

    /** Dosya adı damgaya girmeyecek, içeriği oyunla ilgisiz olan dosyalar. */
    static boolean ignored(String entryName) {
        String n = entryName.replace('\\', '/');
        while (n.startsWith("/")) n = n.substring(1);
        String low = n.toLowerCase(Locale.ROOT);
        if (low.equals("fabric.mod.json") || low.equals("quilt.mod.json") || low.equals("pack.mcmeta")) return true;
        if (low.endsWith(".jar")) return true;  // iç içe modlar kendi damgasını alır
        if (low.startsWith("meta-inf/")) {
            String f = low.substring("meta-inf/".length());
            return f.equals("manifest.mf") || f.endsWith(".sf") || f.endsWith(".rsa") || f.endsWith(".dsa") || f.endsWith(".ec")
                    || f.startsWith("jars/") || f.startsWith("maven/");
        }
        return false;
    }

    /** CRC32 ve boyuttan 32 bitlik karışık anahtar (splitmix64'ün üst yarısı): yakın değerler bile dağılır. */
    static long key(long crc, long size) {
        long z = (crc & 0xffffffffL) ^ (size * 0x9E3779B97F4A7C15L);
        z = (z ^ (z >>> 30)) * 0xBF58476D1CE4E5B9L;
        z = (z ^ (z >>> 27)) * 0x94D049BB133111EBL;
        return (z ^ (z >>> 31)) >>> 32;
    }

    /** Ham anahtarlardan damga (en küçük K, tekrarsız). Boş dosyalar (boyut 0) çağıran tarafından atlanır. */
    public static ModStamp ofKeys(Iterable<Long> all) {
        TreeSet<Long> smallest = new TreeSet<>(Long::compareUnsigned);
        for (long k : all) {
            smallest.add(k);
            if (smallest.size() > K) smallest.pollLast();
        }
        long[] out = new long[smallest.size()];
        int i = 0;
        for (long k : smallest) out[i++] = k;
        return new ModStamp(out);
    }

    /** Jar: yalnızca merkezi dizin okunur (CRC ve boyut zaten orada), dosyalar açılmaz. 100 MB'lık mod bile milisaniyeler. */
    public static ModStamp ofJar(Path jar) throws IOException {
        List<Long> all = new ArrayList<>();
        try (ZipFile z = new ZipFile(jar.toFile())) {
            for (Enumeration<? extends ZipEntry> en = z.entries(); en.hasMoreElements(); ) {
                ZipEntry e = en.nextElement();
                if (e.isDirectory() || e.getSize() <= 0 || e.getCrc() < 0 || ignored(e.getName())) continue;
                all.add(key(e.getCrc(), e.getSize()));
            }
        }
        return ofKeys(all);
    }

    /** Klasör ya da (iç içe jar için) bellek içi zip kök yolu: dosyalar okunup CRC32 hesaplanır. */
    public static ModStamp ofTree(Path root) throws IOException {
        List<Long> all = new ArrayList<>();
        List<Path> files;
        try (Stream<Path> s = Files.walk(root)) {
            files = s.filter(Files::isRegularFile).toList();
        }
        byte[] buf = new byte[1 << 16];
        for (Path p : files) {
            String rel = root.relativize(p).toString();
            if (ignored(rel)) continue;
            CRC32 crc = new CRC32();
            long size = 0;
            try (InputStream in = Files.newInputStream(p)) {
                for (int n; (n = in.read(buf)) > 0; ) {
                    crc.update(buf, 0, n);
                    size += n;
                }
            }
            if (size > 0) all.add(key(crc.getValue(), size));
        }
        return ofKeys(all);
    }

    /** Yol bir jar dosyasıysa merkezi dizinden, klasörse ağaçtan damga. */
    public static ModStamp of(Path p) throws IOException {
        return Files.isRegularFile(p) ? ofJar(p) : ofTree(p);
    }

    /**
     * Benzerlik (0..1): iki damganın birleşiminin en küçük K anahtarından kaçı ikisinde de var. Bottom-k MinHash'in
     * yansız Jaccard tahmini. Biri kullanılamazsa 0.
     */
    public double similarity(ModStamp o) {
        if (o == null || !usable() || !o.usable()) return 0;
        TreeSet<Long> union = new TreeSet<>(Long::compareUnsigned);
        for (long k : keys) union.add(k);
        for (long k : o.keys) union.add(k);
        int take = Math.min(K, Math.min(keys.length, o.keys.length)), both = 0, n = 0;
        for (long k : union) {
            if (n++ >= take) break;
            if (contains(keys, k) && contains(o.keys, k)) both++;
        }
        return take == 0 ? 0 : (double) both / take;
    }

    private static boolean contains(long[] sorted, long k) {
        for (long x : sorted) if (x == k) return true;
        return false;
    }

    public boolean sameAs(ModStamp o) { return similarity(o) >= SAME_THRESHOLD; }

    /** Metin biçimi: K'ya kadar 8 hex'lik anahtar, aralarında ayraç yok (yalnız [0-9a-f]). */
    public String hex() {
        StringBuilder sb = new StringBuilder(keys.length * 8);
        for (long k : keys) sb.append(String.format("%08x", k));
        return sb.toString();
    }

    /** hex()'in tersi. Biçim dışı (uzunluk 8'in katı değil, K'dan fazla, hex dışı, sırasız) ise null. */
    public static ModStamp parse(String hex) {
        if (hex == null || hex.length() % 8 != 0 || hex.length() > K * 8 || !hex.matches("[0-9a-f]*")) return null;
        long[] k = new long[hex.length() / 8];
        for (int i = 0; i < k.length; i++) k[i] = Long.parseLong(hex.substring(i * 8, i * 8 + 8), 16);
        for (int i = 1; i < k.length; i++) if (Long.compareUnsigned(k[i - 1], k[i]) >= 0) return null;
        return new ModStamp(k);
    }

    @Override
    public boolean equals(Object o) { return o instanceof ModStamp m && Arrays.equals(keys, m.keys); }

    @Override
    public int hashCode() { return Arrays.hashCode(keys); }

    @Override
    public String toString() { return hex(); }

    /** Geliştirici aracı: `java -cp core.jar com.hybridengine.core.ModStamp hile.jar` damgayı yazar (yerleşik liste için). */
    public static void main(String[] args) throws IOException {
        for (String a : args) {
            ModStamp s = of(Path.of(a));
            System.out.println(s.hex() + "  " + a + (s.usable() ? "" : "  (az dosya: kullanılamaz)"));
        }
    }
}
