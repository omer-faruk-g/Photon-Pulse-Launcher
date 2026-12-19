package com.hybridengine.core;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Properties;

import com.hybridengine.core.horizon.HorizonConfig;
import com.hybridengine.core.horizon.HorizonMesher;
import com.hybridengine.core.horizon.HorizonRegion;
import com.hybridengine.core.horizon.HorizonStore;

/** 7.5 Uzak Ufuk: ayarlar, bölge dosyası, karo sürümleri, ağ üretimi. CoreTest çağırır. */
public final class HorizonTest {
    private static int fail;

    private static void check(boolean ok, String what) {
        System.out.println((ok ? "OK   " : "HATA ") + what);
        if (!ok) fail++;
    }

    private static Properties props(String... kv) {
        Properties p = new Properties();
        for (int i = 0; i < kv.length; i += 2) p.setProperty(kv[i], kv[i + 1]);
        return p;
    }

    public static int run() throws Exception {
        // ayarlar
        HorizonConfig d = HorizonConfig.from(props(), props(), false);
        check(!d.enabled() && d.distance() == 32 && d.rdCap() == 8, "ufuk: masaustu varsayilanlari (kapali, 32, sinir 8)");
        HorizonConfig a = HorizonConfig.from(props(), props(), true);
        check(a.distance() == 20 && a.rdCap() == 6, "ufuk: Android varsayilanlari (20, sinir 6)");
        HorizonConfig f = HorizonConfig.from(props("horizon.enabled", "true", "horizon.distance", "500", "horizon.rdCap", "x"), props(), false);
        check(f.enabled() && f.distance() == HorizonConfig.MAX_DISTANCE && f.rdCap() == 8, "ufuk: dosya, ust sinir, bozuk sayi");
        HorizonConfig s = HorizonConfig.from(props("horizon.enabled", "true"),
                props("hybridengine.horizon", "false", "hybridengine.horizon.distance", "4"), false);
        check(!s.enabled() && s.distance() == HorizonConfig.MIN_DISTANCE, "ufuk: JVM ozelligi dosyayi ezer, alt sinir");
        HorizonConfig on = HorizonConfig.from(props("horizon.enabled", "true", "horizon.rdCap", "0"), props(), false);
        check(on.sessionRenderDistance(16) == 16, "ufuk: rdCap 0 = gorus mesafesine dokunulmaz");
        check(f.sessionRenderDistance(16) == 8 && f.sessionRenderDistance(5) == 5 && d.sessionRenderDistance(16) == 16,
                "ufuk: oturum gorus mesafesi (yalniz asagi, kapaliyken degismez)");
        check(HorizonConfig.from(props("horizon.distance", "12", "horizon.rdCap", "16"), props(), false).rdCap() == 0,
                "ufuk: sinir ufuktan buyukse yok sayilir");

        // bölge dosyası
        HorizonRegion r = new HorizonRegion();
        r.set(0, 0, 64, 0x112233);
        r.set(127, 127, -60, 0xABCDEF);
        ByteArrayOutputStream bo = new ByteArrayOutputStream();
        r.write(bo);
        HorizonRegion back = HorizonRegion.read(new ByteArrayInputStream(bo.toByteArray()));
        check(back.height(0, 0) == 64 && back.color(127, 127) == 0xABCDEF && back.height(127, 127) == -60
                && back.height(5, 5) == HorizonRegion.NONE && back.filled() == 2 && !r.dirty(), "ufuk: bolge dosyasi gidip geldi");
        check(bo.size() < 2000, "ufuk: bos bolge sikisir (" + bo.size() + " bayt)");
        boolean bad = false;
        try {
            HorizonRegion.read(new ByteArrayInputStream(new byte[] {1, 2, 3, 4, 5, 6, 7, 8}));
        } catch (java.io.IOException e) {
            bad = true;
        }
        check(bad, "ufuk: bozuk dosya reddedilir");

        // depo + karo sürümleri + kayıt/yükleme
        Path dir = Files.createTempDirectory("he-ufuk");
        HorizonStore st = new HorizonStore(dir);
        int v0 = st.tileVersion(0, 0);
        st.setCell(5, 5, 70, 0x00FF00);
        check(st.tileVersion(0, 0) > v0 && st.tileVersion(1, 0) == 0, "ufuk: hucre karosunu eskitir");
        st.setCell(15, 3, 70, 0x00FF00);
        check(st.tileVersion(1, 0) == 1, "ufuk: kenar hucresi komsu karoyu da eskitir");
        int v1 = st.tileVersion(0, 0);
        st.setCell(5, 5, 70, 0x00FF00);
        check(st.tileVersion(0, 0) == v1, "ufuk: ayni deger surum degistirmez");
        st.setCell(-1, -1, 10, 0x0000FF);  // negatif koordinat: bölge -1,-1
        check(st.hasRegion(-1, -1) && st.region(-1, -1).height(127, 127) == 10, "ufuk: negatif koordinat bolgesi");
        check(st.saveDirty() == 2 && st.saveDirty() == 0, "ufuk: yalniz degisen bolgeler yazilir");
        HorizonStore st2 = new HorizonStore(dir);
        st2.setCell(6, 5, 99, 0x123456);  // bu oturumda örneklenen
        check(st2.load(0, 0) && st2.region(0, 0).height(5, 5) == 70 && st2.region(0, 0).height(6, 5) == 99
                && st2.tileVersion(0, 0) > 1, "ufuk: dosya bos hucrelere katilir, yenisi korunur");
        check(!st2.load(9, 9), "ufuk: dosyasi olmayan bolge");
        // bellekten atılan bölge geri dönüldüğünde yeniden yüklenebilmeli
        HorizonStore st3 = new HorizonStore(dir);
        check(st3.requestLoad(0, 0) && !st3.requestLoad(0, 0) && st3.load(0, 0), "ufuk: bolge bir kez istenir");
        st3.evictBeyond(20, 20, 1);
        check(!st3.hasRegion(0, 0) && st3.requestLoad(0, 0), "ufuk: atilan bolge yeniden istenebilir");
        // yazılamayan bölge kirli kalır (atılmaz, sonra yeniden denenir)
        HorizonStore unw = new HorizonStore(dir.resolve("dosya-degil"));
        Files.writeString(dir.resolve("dosya-degil"), "x");
        unw.setCell(1, 1, 5, 0x111111);
        boolean threw = false;
        try {
            unw.saveDirty();
        } catch (java.io.IOException e) {
            threw = true;
        }
        unw.evictBeyond(50, 50, 1);
        check(threw && unw.hasRegion(0, 0) && unw.region(0, 0).dirty(), "ufuk: yazilamayan bolge kirli kalir");

        // ağ
        HorizonStore m = new HorizonStore(null);
        for (int z = 0; z < 16; z++) for (int x = 0; x < 16; x++) m.setCell(x, z, 63, 0x808080);
        ByteBuffer buf = HorizonMesher.allocate();
        HorizonMesher mesher = new HorizonMesher();
        HorizonMesher.Mesh flat = mesher.build(m, 0, 0, 1, buf);
        // 256 üst yüz; komşu karolarda veri yok: kenardaki 64 yüze 16 blokluk etek
        check(flat.quads() == 256 + 64 && buf.limit() == flat.quads() * 4 * HorizonMesher.VERTEX_BYTES
                && flat.maxY() == 64 && flat.minY() == 64 - 16, "ufuk: duz karo agi (ust + etek)");
        HorizonMesher.Mesh coarse = mesher.build(m, 0, 0, 4, buf);
        check(coarse.quads() == 16 + 16, "ufuk: kaba adim (16 blok) daha az dortgen");
        m.setCell(3, 3, 80, 0xFF0000);  // tek tepe
        HorizonMesher.Mesh hill = mesher.build(m, 0, 0, 1, buf);
        check(hill.quads() == 256 + 64 + 4 && hill.maxY() == 81, "ufuk: tepe dort yan yuz ekler");
        float y0 = buf.getFloat(4);
        check(y0 == 64f, "ufuk: ilk kose ust yuz yuksekligi (blok ustu)");
        HorizonMesher.Mesh empty = mesher.build(m, 5, 5, 2, buf);
        check(empty.quads() == 0 && buf.limit() == 0, "ufuk: bos karo");
        check(HorizonMesher.stepFor(100) == 1 && HorizonMesher.stepFor(300) == 2 && HorizonMesher.stepFor(900) == 4,
                "ufuk: uzakliga gore adim");
        // renk: üst yüz gölgesiz, yan yüz 0.6/0.8
        mesher.build(m, 0, 0, 1, buf);
        int first = buf.getInt(12);
        check((buf.order() == java.nio.ByteOrder.LITTLE_ENDIAN ? first & 255 : (first >>> 24)) == 0x80, "ufuk: ust yuz rengi golgesiz");
        return fail;
    }
}
