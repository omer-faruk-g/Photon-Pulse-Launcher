package com.hybridengine.core.horizon;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

/**
 * Bir dünyanın (bir boyutun) Uzak Ufuk verisi: bölgeler + karo sürümleri. Karo = 16x16 hücre (64x64 blok), ağ
 * birimi. Bir hücre değişince karosunun (kenardaysa komşu karonun da) sürümü artar; çizici eski sürümlü karoyu
 * yeniden üretir. İş parçacığı güvenli.
 */
public final class HorizonStore {
    public static final int TILE_CELLS = 16;
    public static final int TILE_BLOCKS = TILE_CELLS * HorizonRegion.CELL_BLOCKS;  // 64
    private final Map<Long, HorizonRegion> regions = new ConcurrentHashMap<>();
    private final Map<Long, Integer> tileVersions = new ConcurrentHashMap<>();
    // Diskten yükleme isteği gönderilmiş bölgeler. Bölge bellekten atılınca buradan da düşer, yoksa oyuncu geri
    // döndüğünde dosyası bir daha okunmaz ve ufuk o bölgede boş kalır.
    private final java.util.Set<Long> requested = ConcurrentHashMap.newKeySet();
    private final Path dir;  // null = yalnız bellek (testler)

    public HorizonStore(Path dir) {
        this.dir = dir;
    }

    public Path dir() {
        return dir;
    }

    public static long key(int x, int z) {
        return ((long) x << 32) ^ (z & 0xFFFFFFFFL);
    }

    public HorizonRegion region(int rx, int rz) {
        return regions.get(key(rx, rz));
    }

    public boolean hasRegion(int rx, int rz) {
        return regions.containsKey(key(rx, rz));
    }

    private HorizonRegion regionOrCreate(int rx, int rz) {
        return regions.computeIfAbsent(key(rx, rz), k -> new HorizonRegion());
    }

    /** true: bu bölge için diskten yükleme daha önce istenmedi (çağıran şimdi yüklemeli). */
    public boolean requestLoad(int rx, int rz) {
        return requested.add(key(rx, rz));
    }

    /** Dünya hücre koordinatı (blok >> 2). */
    public void setCell(int cx, int cz, int h, int rgb) {
        HorizonRegion r = regionOrCreate(cx >> 7, cz >> 7);
        if (!r.set(cx & 127, cz & 127, h, rgb)) return;
        int tx = Math.floorDiv(cx, TILE_CELLS), tz = Math.floorDiv(cz, TILE_CELLS);
        bump(tx, tz);
        int ix = Math.floorMod(cx, TILE_CELLS), iz = Math.floorMod(cz, TILE_CELLS);
        if (ix == 0) bump(tx - 1, tz);
        if (ix == TILE_CELLS - 1) bump(tx + 1, tz);
        if (iz == 0) bump(tx, tz - 1);
        if (iz == TILE_CELLS - 1) bump(tx, tz + 1);
    }

    private void bump(int tx, int tz) {
        tileVersions.merge(key(tx, tz), 1, Integer::sum);
    }

    public int tileVersion(int tx, int tz) {
        return tileVersions.getOrDefault(key(tx, tz), 0);
    }

    /** Bir bölgenin bütün karolarını eskitir (dosyadan yüklendiğinde). */
    private void bumpRegion(int rx, int rz) {
        int t0x = rx * (HorizonRegion.CELLS / TILE_CELLS), t0z = rz * (HorizonRegion.CELLS / TILE_CELLS);
        int n = HorizonRegion.CELLS / TILE_CELLS;
        for (int z = -1; z <= n; z++) for (int x = -1; x <= n; x++) bump(t0x + x, t0z + z);
    }

    /** cx0/cz0'dan başlayan w x d hücreyi kopyalar; verisi olmayan hücre NONE. */
    public void snapshot(int cx0, int cz0, int w, int d, short[] hOut, int[] cOut) {
        java.util.Arrays.fill(hOut, 0, w * d, HorizonRegion.NONE);
        int cx1 = cx0 + w, cz1 = cz0 + d;
        for (int rz = cz0 >> 7; rz <= (cz1 - 1) >> 7; rz++) {
            for (int rx = cx0 >> 7; rx <= (cx1 - 1) >> 7; rx++) {
                HorizonRegion r = regions.get(key(rx, rz));
                if (r == null) continue;
                int ax = Math.max(cx0, rx << 7), az = Math.max(cz0, rz << 7);
                int bx = Math.min(cx1, (rx + 1) << 7), bz = Math.min(cz1, (rz + 1) << 7);
                r.copy(ax - (rx << 7), az - (rz << 7), bx - ax, bz - az, hOut, cOut, w, ax - cx0, az - cz0);
            }
        }
    }

    // ---- dosya (çağıran kendi G/Ç iş parçacığında çağırır) ----

    private Path file(int rx, int rz) {
        return dir.resolve("r." + rx + "." + rz + ".pplh");
    }

    /** Dosyadaki bölgeyi belleğe katar (bellekteki hücreler korunur). false: dosya yok ya da bozuk. */
    public boolean load(int rx, int rz) {
        if (dir == null) return false;
        Path f = file(rx, rz);
        if (!Files.isRegularFile(f)) return false;
        try (InputStream in = Files.newInputStream(f)) {
            HorizonRegion old = HorizonRegion.read(in);
            regionOrCreate(rx, rz).mergeOlder(old);
            bumpRegion(rx, rz);
            return true;
        } catch (IOException | RuntimeException e) {
            return false;
        }
    }

    /** Değişen bölgeleri atomik olarak yazar (geçici dosya + taşıma). Yazılan bölge sayısı. */
    public synchronized int saveDirty() throws IOException {
        if (dir == null) return 0;
        int n = 0;
        List<Map.Entry<Long, HorizonRegion>> list = new ArrayList<>(regions.entrySet());
        for (Map.Entry<Long, HorizonRegion> e : list) {
            HorizonRegion r = e.getValue();
            if (!r.dirty() || r.filled() == 0) continue;
            Files.createDirectories(dir);
            int rx = (int) (e.getKey() >> 32), rz = (int) (long) e.getKey();
            Path f = file(rx, rz), tmp = dir.resolve(f.getFileName() + ".tmp");
            try {
                try (OutputStream out = Files.newOutputStream(tmp)) {
                    r.write(out);
                }
                try {
                    Files.move(tmp, f, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
                } catch (java.nio.file.AtomicMoveNotSupportedException ame) {
                    Files.move(tmp, f, StandardCopyOption.REPLACE_EXISTING);  // bazı dosya sistemleri (ağ, FAT)
                }
            } catch (IOException ioe) {
                r.markDirty();  // yazılamadı: bellekten atılmasın, sonraki kayıtta yeniden denensin
                throw ioe;
            }
            n++;
        }
        return n;
    }

    /** Uzaktaki bölgeleri bellekten atar (önce kaydedilmiş olmalı). */
    public void evictBeyond(int crx, int crz, int keepRadius) {
        regions.entrySet().removeIf(e -> {
            int rx = (int) (e.getKey() >> 32), rz = (int) (long) e.getKey();
            return (Math.abs(rx - crx) > keepRadius || Math.abs(rz - crz) > keepRadius) && !e.getValue().dirty();
        });
        // Bellekte olmayan bölgelerin yükleme işaretleri kalkar: oyuncu geri dönünce dosyadan yeniden okunur.
        requested.removeIf(k -> !regions.containsKey(k));
    }

    public int regionCount() {
        return regions.size();
    }
}
