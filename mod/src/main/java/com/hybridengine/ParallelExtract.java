package com.hybridengine;

import java.util.List;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.locks.LockSupport;

import net.minecraft.client.Camera;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.renderer.entity.EntityRenderDispatcher;
import net.minecraft.client.renderer.entity.EntityRenderer;
import net.minecraft.client.renderer.entity.state.EntityRenderState;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.util.Mth;
import net.minecraft.world.TickRateManager;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.LivingEntity;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.phys.Vec3;

/**
 * 7.8 çok çekirdekli varlık hazırlığı ({@code feature.parallelExtract}). 1.21.7 her karede her görünür varlığın render
 * durumunu (konum, poz, animasyon, eldeki eşya modelleri, zırh, isim...) render thread'inde tek tek çıkarır; kalabalık
 * sahnelerde bu, karenin en büyük CPU işlerinden biridir. Burada LevelRenderer.renderEntities başında uygun varlıkların
 * durumu birkaç yardımcı thread'e (ve render thread'inin kendisine) paylaştırılarak önceden çıkarılır; çizim sırasında
 * EntityRenderDispatcher hazır durumu alır, çizim (GL / tampon) yine render thread'inde ve aynı sırada yapılır.
 * <p>
 * Neden güvenli: kare çizilirken dünya değişmez (istemci tick'i, paket işleme ve ışık güncellemesi render thread'inde,
 * kareden önce biter); çıkarım yalnızca okur ve her varlık kendi durum nesnesine yazar (vanilla'nın renderer başına tek
 * paylaşılan durumu kullanılmaz). Kapsam bilerek dar: yalnızca vanilla (minecraft:) canlılar, vanilla renderer'larla,
 * oyuncular hariç, ilk tick'indeki varlıklar hariç. Yardımcı thread'de hata olursa o varlık render thread'inde vanilla
 * yoldan çıkarılır (sonuç aynı); üst üste hatada özellik oturum boyunca kapanır.
 * <p>
 * Thread'ler: min(4, çekirdek - 2), daemon, düşük öncelikli değil (kare bunları bekler); 2 çekirdek ve altında kapalı.
 * Az varlıkta ({@link #MIN_ENTITIES} altı) eşgüdüm maliyeti kazançtan büyük olduğundan çalışmaz.
 */
public final class ParallelExtract {
    private ParallelExtract() {}

    public static boolean enabled = true;
    public static final int MIN_ENTITIES = 32;
    private static final int BATCH = 8;
    private static final double FAR_SQ = 32.0 * 32.0, FAR_PRESSURE_SQ = 12.0 * 12.0;  // EntityRenderDispatcherMixin ile aynı

    private static final int THREADS = Math.min(4, Runtime.getRuntime().availableProcessors() - 2);
    private static Worker[] workers;
    private static boolean failed;
    private static int errors;
    public static String status = "kurulmadi";
    public static long prepared, fallbacks, frames;

    // ---- iş paylaşımı (render thread doldurur, yardımcılar okur; yayınlama 'gen' volatile yazımıyla)
    private static Entity[] items = new Entity[256];
    private static EntityRenderer<?, ?>[] renderers = new EntityRenderer<?, ?>[256];
    private static float[] partial = new float[256];
    private static boolean[] far = new boolean[256];
    private static int count;
    private static long frame;
    private static final AtomicInteger next = new AtomicInteger(), done = new AtomicInteger(), failures = new AtomicInteger();
    private static volatile long gen;

    private static final class Worker extends Thread {
        boolean far;  // LayerRenderStateMixin / EquipmentLayerRendererMixin okur (bu thread'in o anki varlığı)
        long seen;

        Worker(int i) {
            super("PPL-Extract-" + i);
            setDaemon(true);
        }

        @Override
        public void run() {
            while (true) {
                long g = gen;
                if (g == seen) {
                    LockSupport.park(this);
                    continue;
                }
                seen = g;
                work(this);
            }
        }
    }

    /** Yardımcı thread'de çıkarılan varlık uzak mı (parıltı budaması). Render thread'inde false. */
    public static boolean workerFar() {
        return Thread.currentThread() instanceof Worker w && w.far;
    }

    /** LevelRenderer.renderEntities başında (render thread). */
    public static void prepare(List<Entity> list, Camera camera, DeltaTracker delta, TickRateManager tick, EntityRenderDispatcher disp) {
        if (!enabled || failed || THREADS < 1 || list.size() < MIN_ENTITIES) return;
        if (workers == null) {
            workers = new Worker[THREADS];
            for (int i = 0; i < THREADS; i++) (workers[i] = new Worker(i)).start();
            status = "hazir (" + THREADS + " yardimci thread)";
            HybridEngineClient.LOG.info("Paralel varlik hazirligi {}", status);
        }
        Vec3 cam = camera.getPosition();
        double farSq = HybridFlags.pressure >= 2 ? FAR_PRESSURE_SQ : FAR_SQ;
        int n = 0;
        frame++;
        for (Entity e : list) {
            if (!(e instanceof LivingEntity) || e instanceof Player || e.tickCount == 0) continue;
            if (!"minecraft".equals(BuiltInRegistries.ENTITY_TYPE.getKey(e.getType()).getNamespace())) continue;
            EntityRenderer<?, ?> r = disp.getRenderer(e);
            if (!r.getClass().getName().startsWith("net.minecraft.")) continue;
            if (n == items.length) grow();
            float g = delta.getGameTimeDeltaPartialTick(!tick.isEntityFrozen(e));
            items[n] = e;
            renderers[n] = r;
            partial[n] = g;
            if (HybridFlags.glint) {
                double dx = Mth.lerp(g, e.xOld, e.getX()) - cam.x, dy = Mth.lerp(g, e.yOld, e.getY()) - cam.y, dz = Mth.lerp(g, e.zOld, e.getZ()) - cam.z;
                far[n] = dx * dx + dy * dy + dz * dz > farSq;
            } else far[n] = false;
            n++;
        }
        if (n < MIN_ENTITIES) {
            clearItems(n);
            return;
        }
        count = n;
        done.set(0);
        failures.set(0);
        next.set(0);  // son: geç kalan bir yardımcı ancak bundan sonra iş alabilir ve count/frame'i taze okur
        gen = frame;  // volatile yazım: yukarıdaki diziler yardımcılara görünür
        for (Worker w : workers) LockSupport.unpark(w);
        work(null);  // render thread de çalışır
        while (done.get() < n) Thread.onSpinWait();
        frames++;
        int f = failures.get();
        fallbacks += f;
        prepared += n - f;
        if (f > 0 && ++errors >= 3) {
            failed = true;
            status = "kapali (yardimci thread'de tekrarlayan hata; vanilla yol)";
            HybridEngineClient.LOG.warn("Paralel varlik hazirligi {}", status);
        } else if (f == 0) errors = 0;
        clearItems(n);
    }

    private static void work(Worker w) {
        while (true) {
            int start = next.getAndAdd(BATCH);
            int n = count;  // getAndAdd'den sonra: bu karenin değerleri
            long fr = frame;
            if (start >= n) return;
            int end = Math.min(n, start + BATCH);
            for (int i = start; i < end; i++) {
                try {
                    extract(items[i], renderers[i], partial[i], far[i], w, fr);
                } catch (Throwable t) {
                    ((ExtractSlot) items[i]).hybridengine$xSet(null, null, 0);
                    if (failures.getAndIncrement() == 0) HybridEngineClient.LOG.warn("Paralel cikarim hatasi ({}): {}", items[i].getType(), t.toString());
                } finally {
                    done.incrementAndGet();
                }
            }
        }
    }

    @SuppressWarnings({"unchecked", "rawtypes"})
    private static void extract(Entity e, EntityRenderer r, float g, boolean isFar, Worker w, long fr) {
        ExtractSlot slot = (ExtractSlot) e;
        Object st = slot.hybridengine$xState();
        EntityRenderState state = slot.hybridengine$xRenderer() == r && st instanceof EntityRenderState s ? s : (EntityRenderState) r.createRenderState();
        if (w != null) w.far = isFar;
        else HybridFlags.farEntity = isFar;
        try {
            r.extractRenderState(e, state, g);
        } finally {
            if (w != null) w.far = false;
            else HybridFlags.farEntity = false;
        }
        MobLod.apply(state);
        slot.hybridengine$xSet(state, r, fr);
    }

    /** EntityRenderDispatcher.render içinde createRenderState yerine: bu kare hazırlanmışsa durum, değilse null. */
    public static EntityRenderState take(Entity e, Object renderer) {
        ExtractSlot slot = (ExtractSlot) e;
        if (slot.hybridengine$xFrame() != frame || frame == 0 || slot.hybridengine$xRenderer() != renderer) return null;
        Object st = slot.hybridengine$xState();
        slot.hybridengine$xSet(st, renderer, 0);  // tek kullanımlık (aynı karede ikinci çizim vanilla çıkarır)
        return st instanceof EntityRenderState s ? s : null;
    }

    private static void clearItems(int n) {
        for (int i = 0; i < n; i++) {
            items[i] = null;
            renderers[i] = null;
        }
    }

    private static void grow() {
        int m = items.length * 2;
        items = java.util.Arrays.copyOf(items, m);
        renderers = java.util.Arrays.copyOf(renderers, m);
        partial = java.util.Arrays.copyOf(partial, m);
        far = java.util.Arrays.copyOf(far, m);
    }
}
