package com.hybridengine.fairplay;

import java.io.InputStream;
import java.io.Reader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HexFormat;
import java.util.List;
import java.util.Properties;

import com.hybridengine.core.FairPlayPolicy;
import com.hybridengine.core.FairPlayProof;
import com.hybridengine.core.NonceBook;

import net.fabricmc.fabric.api.client.networking.v1.ClientConfigurationNetworking;
import net.fabricmc.fabric.api.event.player.AttackEntityCallback;
import net.fabricmc.fabric.api.event.lifecycle.v1.ServerTickEvents;
import net.fabricmc.fabric.api.networking.v1.PayloadTypeRegistry;
import net.fabricmc.fabric.api.networking.v1.ServerConfigurationConnectionEvents;
import net.fabricmc.fabric.api.networking.v1.ServerConfigurationNetworking;
import net.fabricmc.fabric.api.networking.v1.ServerPlayConnectionEvents;
import net.fabricmc.loader.api.FabricLoader;
import net.fabricmc.loader.api.ModContainer;
import net.minecraft.client.server.IntegratedServer;
import net.minecraft.network.chat.Component;
import net.minecraft.server.MinecraftServer;
import net.minecraft.world.InteractionResult;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * v6.3 PPL Fair-Play (LAN Adil Oyun Koruması). Yalnızca şu üç koşul birlikte doğruysa çalışır:
 *   1) sunucu bu oyuncunun kendi entegre sunucusu ve dünya LAN'a açık (isPublished),
 *   2) hybridengine.properties'te fairplay.enabled=true (launcher'daki anahtar),
 *   3) bağlanan oyuncu dünya sahibi değil.
 * Tek oyunculuda ve harici sunucularda hiçbir paket gönderilmez, hiçbir tick işi yapılmaz. Hiçbir dosyaya dokunulmaz.
 */
public final class FairPlay {
    static final Logger LOG = LoggerFactory.getLogger("HybridEngine/FairPlay");
    private static Path props;
    private static volatile FairPlayPolicy policy;
    private static final NonceBook pending = new NonceBook();  // v6.4: bağlantı başına nonce (sınırlı, 60 sn)
    private static String jarSha;

    private FairPlay() {}

    public static void init(Path hybridDir) {
        props = hybridDir.resolve("hybridengine.properties");
        PayloadTypeRegistry.configurationS2C().register(FairPlayPayloads.Challenge.TYPE, FairPlayPayloads.Challenge.CODEC);
        PayloadTypeRegistry.configurationC2S().register(FairPlayPayloads.Report.TYPE, FairPlayPayloads.Report.CODEC);
        initClient();
        initHost();
    }

    // ---- Konuk tarafı: dünya sahibi sorarsa mod listesini imzalayıp gönderir ----
    private static void initClient() {
        ClientConfigurationNetworking.registerGlobalReceiver(FairPlayPayloads.Challenge.TYPE, (payload, ctx) -> {
            if (!FairPlayProof.validNonce(payload.nonce())) return;  // v6.4: bozuk/kötü niyetli sunucu: yanıt yok, çökme yok
            String canonical = FairPlayProof.canonical(modIds(), jarSha256());
            ctx.responseSender().sendPacket(new FairPlayPayloads.Report(canonical, FairPlayProof.sign(payload.nonce(), canonical)));
        });
    }

    static List<String> modIds() {
        List<String> ids = new ArrayList<>();
        for (ModContainer m : FabricLoader.getInstance().getAllMods()) {
            String id = m.getMetadata().getId();
            if (id.equals("java") || id.equals("minecraft") || id.startsWith("fabric-")) continue;  // yerleşik / API modülleri
            ids.add(id);
        }
        return ids;
    }

    static synchronized String jarSha256() {
        if (jarSha != null) return jarSha;
        jarSha = "";
        try {
            ModContainer me = FabricLoader.getInstance().getModContainer("hybridengine").orElse(null);
            if (me != null)
                for (Path p : me.getOrigin().getPaths())
                    if (Files.isRegularFile(p)) {
                        MessageDigest md = MessageDigest.getInstance("SHA-256");
                        try (InputStream in = Files.newInputStream(p)) {
                            byte[] buf = new byte[1 << 16];
                            for (int n; (n = in.read(buf)) > 0; ) md.update(buf, 0, n);
                        }
                        jarSha = HexFormat.of().formatHex(md.digest());
                        break;
                    }
        } catch (Exception e) {
            LOG.warn("hybridengine.jar ozeti alinamadi", e);
        }
        return jarSha;
    }

    // ---- Dünya sahibi tarafı ----
    static boolean active(MinecraftServer server) {
        if (!(server instanceof IntegratedServer) || !server.isPublished()) return false;
        Properties p = new Properties();
        try (Reader r = Files.newBufferedReader(props)) {
            p.load(r);
        } catch (Exception e) {
            return false;
        }
        return "true".equals(p.getProperty("fairplay.enabled", "false").trim());
    }

    static FairPlayPolicy policy() {
        FairPlayPolicy p = policy;
        if (p == null) policy = p = FairPlayPolicy.load();
        return p;
    }

    private static void initHost() {
        ServerConfigurationConnectionEvents.CONFIGURE.register((handler, server) -> {
            if (!active(server) || server.isSingleplayerOwner(handler.getOwner())) return;
            if (!ServerConfigurationNetworking.canSend(handler, FairPlayPayloads.Challenge.TYPE)) {
                LOG.info("[FairPlay] {} reddedildi: HybridEngine yok", handler.getOwner().getName());
                handler.disconnect(Component.literal(FairPlayPolicy.NO_ENGINE_MESSAGE));
                return;
            }
            byte[] nonce = FairPlayProof.nonce();
            pending.put(handler.getOwner().getId().toString(), nonce, System.currentTimeMillis());
            handler.addTask(new FairPlayTask(nonce));
        });
        ServerConfigurationNetworking.registerGlobalReceiver(FairPlayPayloads.Report.TYPE, (payload, ctx) -> {
            var handler = ctx.networkHandler();
            byte[] nonce = pending.take(handler.getOwner().getId().toString(), System.currentTimeMillis());
            // v6.4: imza + biçim birlikte denetlenir; biçim dışı liste (denetim karakteri, 1024'ten çok mod) reddedilir.
            List<String> ids = FairPlayPolicy.parseReport(payload.canonical());
            if (ids == null || !FairPlayProof.verify(nonce, payload.canonical(), payload.mac())) {
                handler.disconnect(Component.literal(FairPlayPolicy.BAD_PROOF_MESSAGE));
                return;
            }
            List<String> bad = policy().blocked(ids);
            if (!bad.isEmpty()) {
                LOG.info("[FairPlay] {} reddedildi: {}", handler.getOwner().getName(), bad);
                handler.disconnect(Component.literal(FairPlayPolicy.rejectMessage(bad)));
                return;
            }
            LOG.info("[FairPlay] {} kabul edildi ({} mod)", handler.getOwner().getName(), ids.size());
            handler.completeTask(FairPlayTask.KEY);
        });
        // v6.4: yapılandırmada kopan konuğun nonce'u hemen silinir (NonceBook ayrıca sınırlı ve süreli).
        ServerConfigurationConnectionEvents.DISCONNECT.register((handler, server) -> pending.forget(handler.getOwner().getId().toString()));
        ServerPlayConnectionEvents.DISCONNECT.register((handler, server) -> FairPlayGuard.forget(handler.getPlayer().getUUID()));
        ServerTickEvents.END_SERVER_TICK.register(FairPlayGuard::tick);
        AttackEntityCallback.EVENT.register((player, level, hand, entity, hit) ->
                FairPlayGuard.allowAttack(player, entity) ? InteractionResult.PASS : InteractionResult.FAIL);
    }
}
