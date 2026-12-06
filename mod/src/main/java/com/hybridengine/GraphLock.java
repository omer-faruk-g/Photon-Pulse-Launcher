package com.hybridengine;

import org.joml.Matrix4f;
import org.joml.Matrix4fc;

import com.hybridengine.render.RenderScale;

import net.minecraft.client.Camera;
import net.minecraft.util.Mth;
import net.minecraft.world.phys.Vec3;

/**
 * Statik sahne kilidi: kamera, son görünürlük taramasından bu yana 0,05 bloktan ve 0,05°'den az oynadıysa Sodium'un
 * grafik taramasını (OcclusionCuller.findVisible) atlar; önceki karenin çizim listesi aynen kullanılır.
 * Kare hızı yüksekken yürüme ve yavaş bakış bu eşiğin altında kalır. Sunum sınırı açıkken ekrana gidecek karede
 * tarama her zaman yapılır, yani gösterilen kare güncel görünürlükle çizilir. Projeksiyon (FOV, dürbün, sallanma) ya da
 * sis mesafesi değişirse kilit bozulur. Blok/ışık/sıvı değişimleri Sodium'un kendi yollarından (rebuild, upload,
 * section ekle/sil) grafiği yeniler; bu kilit yalnızca setupTerrain'deki kamera kaynaklı çağrıyı süzer. Tahsis yok.
 * benchmark.skyOnly: teren çizilmediği için sunulacak kare istisnası yoktur; ayrıca derleme sonuçlarının kirlettiği
 * grafik de kamera eşik altındayken taranmaz (skyStatic). Upload ve derleme işleme sürer.
 */
public final class GraphLock {
    private GraphLock() {}

    public static boolean enabled = true;
    public static final double MAX_MOVE = 0.05;
    public static final float MAX_DEG = 0.05f;
    public static int skipped, done;
    /** skyOnly: kamera sabitken atlanan RenderSectionManager.update (render thread). */
    public static long skySkipped;

    private static double gx, gy, gz;
    private static float gyaw, gpitch;
    private static boolean have;
    private static float gfog;
    private static Object gmgr;  // dünya/boyut değişince Sodium yeni yönetici kurar: kilit sıfırlanır
    private static final Matrix4f gproj = new Matrix4f();
    private static boolean scanNow;  // allow() bu karede taramaya izin verdi: skyStatic onu atlamaz

    /** SodiumWorldRenderer.setupTerrain içindeki markGraphDirty çağrısından önce: true = taramayı yap. */
    public static boolean allow(Object manager, Camera c, float fogEnd, Matrix4fc proj) {
        if (enabled && have && manager == gmgr && (RenderScale.skyOnly || !PresentCap.dueSoon()) && near(c, fogEnd, proj)) {
            skipped++;
            return false;
        }
        store(manager, c, fogEnd, proj);
        scanNow = true;
        done++;
        return true;
    }

    /**
     * Yalnızca skyOnly: setupTerrain içindeki RenderSectionManager.update'ten önce. true = kamera son taramadan beri eşik
     * altında, grafik taranmaz (needsGraphUpdate kurulu kalır; skyOnly kapanınca ilk karede taranır).
     */
    public static boolean skyStatic(Object manager, Camera c, float fogEnd, Matrix4fc proj) {
        if (!scanNow && enabled && have && manager == gmgr && near(c, fogEnd, proj)) {
            skySkipped++;
            return true;
        }
        scanNow = false;
        store(manager, c, fogEnd, proj);
        return false;
    }

    private static boolean near(Camera c, float fogEnd, Matrix4fc proj) {
        Vec3 p = c.getPosition();
        return Math.abs(p.x - gx) < MAX_MOVE && Math.abs(p.y - gy) < MAX_MOVE && Math.abs(p.z - gz) < MAX_MOVE
                && Math.abs(Mth.wrapDegrees(c.getYRot() - gyaw)) < MAX_DEG && Math.abs(c.getXRot() - gpitch) < MAX_DEG
                && fogEnd == gfog && gproj.equals(proj, 1e-5f);
    }

    private static void store(Object manager, Camera c, float fogEnd, Matrix4fc proj) {
        Vec3 p = c.getPosition();
        have = true;
        gx = p.x;
        gy = p.y;
        gz = p.z;
        gyaw = c.getYRot();
        gpitch = c.getXRot();
        gfog = fogEnd;
        gproj.set(proj);
        gmgr = manager;
    }
}
