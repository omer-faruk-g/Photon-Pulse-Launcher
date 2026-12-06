package com.hybridengine.render;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

import com.hybridengine.GraphLock;
import com.hybridengine.HybridEngineClient;
import com.hybridengine.mixin.ConnectionAccessor;

import io.netty.channel.Channel;

import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.client.server.IntegratedServer;
import net.minecraft.network.Connection;
import net.minecraft.server.ServerTickRateManager;

/**
 * benchmark.skyOnly CPU yükü ve temiz kapanış.
 * <ul>
 * <li>Yerleşik sunucu: skyOnly açıkken vanilla tick dondurma (/tick freeze ile aynı ServerTickRateManager yolu)
 * uygulanır: oyuncu dışındaki entity'ler, blok/sıvı tick'leri, rastgele tick, doğma, hava ve saat durur; oyuncu,
 * bağlantı ve chunk yükleme sürer. Kullanıcı zaten dondurmuşsa dokunulmaz, yalnızca bizim dondurduğumuz geri açılır.</li>
 * <li>Kapanış (ClientLevel.disconnect, pencere kapatma ve "Kaydet ve çık" ortak yolu): skyOnly bu oturum için sıfırlanır,
 * dondurma kaldırılır, sunucu thread'i görevler arasında kısa süre bekletilir ve sunucu tarafı netty kuyrukları
 * boşaltılır. Böylece istemci kanalı kapanırken sunucu kapalı kanala paket yazmaz (ViaFabricPlus'ın hata ayıklama
 * logundaki StacklessClosedChannelException yarışı). Yalnızca skyOnly etkinken çalışır; normal oyunda hiçbir şey yapmaz.</li>
 * </ul>
 * Bekleme süreleri sınırlıdır (en çok ~3 s); zaman aşımında vanilla akış aynen sürer.
 */
public final class SkyOnlyLoad {
    private SkyOnlyLoad() {}

    /** Render/istemci thread'inde sayılır (log ve SelfTest). */
    public static long entitySkipped, blockEntitySkipped, particleTickSkipped;

    private static boolean requested;           // sunucuya dondurma istendi (istemci thread'i)
    private static volatile boolean frozeServer; // dondurmayı biz uyguladık (sunucu thread'i yazar)
    private static CountDownLatch hold;
    private static Channel clientChannel;

    /** END_CLIENT_TICK: skyOnly menüde ayardan yeniden kurulur; dünyadayken sunucu dondurma durumu skyOnly'yi izler. */
    public static void sync(Minecraft mc) {
        if (mc.level == null) RenderScale.skyOnly = RenderScale.skyOnlyCfg;
        IntegratedServer s = mc.getSingleplayerServer();
        boolean want = RenderScale.skyOnly && mc.level != null && s != null && s.isRunning();
        if (want == requested) return;
        requested = want;
        if (s == null) {
            frozeServer = false;
            return;
        }
        s.execute(want ? () -> freeze(s) : () -> unfreeze(s));
    }

    private static void freeze(IntegratedServer s) {
        ServerTickRateManager t = s.tickRateManager();
        if (t.isFrozen()) {
            HybridEngineClient.LOG.info("Ultra benchmark | sunucu zaten dondurulmus, dokunulmadi");
            return;
        }
        t.setFrozen(true);
        frozeServer = true;
        HybridEngineClient.LOG.info("Ultra benchmark | yerlesik sunucu tick'i donduruldu (oyuncu ve chunk yukleme surer)");
    }

    private static void unfreeze(IntegratedServer s) {
        if (!frozeServer) return;
        frozeServer = false;
        s.tickRateManager().setFrozen(false);
        HybridEngineClient.LOG.info("Ultra benchmark | yerlesik sunucu tick'i geri acildi");
    }

    /** ClientLevel.disconnect HEAD (istemci thread'i). */
    public static void beforeDisconnect() {
        if (!RenderScale.skyOnly && !requested && !frozeServer) return;  // normal oyun: dokunulmaz
        Minecraft mc = Minecraft.getInstance();
        RenderScale.skyOnly = false;
        requested = false;
        HybridEngineClient.LOG.info("Ultra benchmark kapanis | skyOnly sifirlandi | atlanan: entity tick {} | BE tick {}"
                + " | parcacik tick {} | teren taramasi {}", entitySkipped, blockEntitySkipped, particleTickSkipped,
                GraphLock.skySkipped);
        ClientPacketListener l = mc.getConnection();
        clientChannel = l != null ? ((ConnectionAccessor) l.getConnection()).hybridengine$channel() : null;
        IntegratedServer s = mc.getSingleplayerServer();
        if (s == null || !s.isRunning()) {
            frozeServer = false;
            return;
        }
        CountDownLatch h = new CountDownLatch(1), parked = new CountDownLatch(1);
        hold = h;
        s.execute(() -> {
            unfreeze(s);
            parked.countDown();
            try {
                h.await(3, TimeUnit.SECONDS);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        });
        boolean ok = false;
        try {
            ok = parked.await(1, TimeUnit.SECONDS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        int drained = drainServer(s);
        HybridEngineClient.LOG.info("Ultra benchmark kapanis | sunucu bekletildi: {} | bosaltilan sunucu kanali {}",
                ok ? "evet" : "zaman asimi", drained);
    }

    /** ClientLevel.disconnect TAIL: istemci kanalı kapandı; sunucu tarafındaki kapanış işlenince sunucu bırakılır. */
    public static void afterDisconnect() {
        CountDownLatch h = hold;
        if (h == null) return;
        hold = null;
        Channel c = clientChannel;
        clientChannel = null;
        if (c != null) c.closeFuture().awaitUninterruptibly(500);
        IntegratedServer s = Minecraft.getInstance().getSingleplayerServer();
        if (s != null) drainServer(s);
        h.countDown();
    }

    // Sunucu tarafı kanalların event loop'larına boş görev: önceden sıraya girmiş yazma ve kapanış görevleri biter.
    private static int drainServer(IntegratedServer s) {
        if (s.getConnection() == null) return 0;
        List<Connection> list = s.getConnection().getConnections(), copy;
        synchronized (list) {
            copy = new ArrayList<>(list);
        }
        int n = 0;
        for (Connection con : copy) {
            Channel ch = ((ConnectionAccessor) con).hybridengine$channel();
            if (ch == null || !ch.isRegistered() || ch.eventLoop().isShuttingDown()) continue;
            ch.eventLoop().submit(() -> {}).awaitUninterruptibly(500);
            n++;
        }
        return n;
    }
}
