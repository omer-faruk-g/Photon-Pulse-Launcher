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
import java.util.concurrent.CompletableFuture;

import com.hybridengine.core.FairPlayPolicy;
import com.hybridengine.core.FairPlayProof;
import com.hybridengine.core.FairPlayStamps;
import com.hybridengine.core.ModStamp;
import com.hybridengine.core.NonceBook;

import net.fabricmc.fabric.api.client.networking.v1.ClientConfigurationNetworking;
import net.fabricmc.fabric.api.event.player.AttackEntityCallback;
import net.fabricmc.fabric.api.event.lifecycle.v1.ServerTickEvents;
import net.fabricmc.fabric.api.networking.v1.PayloadTypeRegistry;
import net.fabricmc.fabric.api.networking.v1.ServerConfigurationConnectionEvents;
import net.fabricmc.fabric.api.networking.v1.ServerConfigurationNetworking;
import net.fabricmc.fabric.api.networking.v1.ServerPlayConnectionEvents;
import net.fabricmc.fabric.api.command.v2.CommandRegistrationCallback;
import net.fabricmc.loader.api.FabricLoader;
import net.fabricmc.loader.api.ModContainer;
import net.minecraft.client.server.IntegratedServer;
import net.minecraft.network.chat.Component;
import net.minecraft.server.MinecraftServer;
import net.minecraft.world.InteractionResult;

import com.hybridengine.core.Log;

/**
 * v6.3 PPL Fair-Play (LAN Adil Oyun Koruması). Yalnızca şu üç koşul birlikte doğruysa çalışır:
 *   1) sunucu bu oyuncunun kendi entegre sunucusu ve dünya LAN'a açık (isPublished),
 *   2) hybridengine.properties'te fairplay.enabled=true (launcher'daki anahtar),
 *   3) bağlanan oyuncu dünya sahibi değil.
 * Tek oyunculuda ve harici sunucularda hiçbir paket gönderilmez, hiçbir tick işi yapılmaz. Hiçbir dosyaya dokunulmaz.
 */
public final class FairPlay {
    static final Log LOG = Log.get("HybridEngine/FairPlay");
    private static Path props;
    private static volatile FairPlayPolicy policy;
    private static final NonceBook pending = new NonceBook();  // v6.4: bağlantı başına nonce (sınırlı, 60 sn)
    private static String jarSha;

    private FairPlay() {}

    public static void init(Path hybridDir) {
        props = hybridDir.resolve("hybridengine.properties");
        StampBook.init(hybridDir.resolve("fairplay_stamps.txt"));
        PayloadTypeRegistry.configurationS2C().register(FairPlayPayloads.Challenge.TYPE, FairPlayPayloads.Challenge.CODEC);
        PayloadTypeRegistry.configurationC2S().register(FairPlayPayloads.Report.TYPE, FairPlayPayloads.Report.CODEC);
        initClient();
        initHost();
    }

    // ---- Konuk tarafı: dünya sahibi sorarsa mod listesini imzalayıp gönderir ----
    private static void initClient() {
        ClientConfigurationNetworking.registerGlobalReceiver(FairPlayPayloads.Challenge.TYPE, (payload, ctx) -> {
            if (!FairPlayProof.validNonce(payload.nonce())) return;  // v6.4: bozuk/kötü niyetli sunucu: yanıt yok, çökme yok
            byte[] nonce = payload.nonce().clone();
            var sender = ctx.responseSender();
            // v7.7: damgalar (mod içeriğinin parmak izi) arka planda hesaplanır; jar'larda yalnız zip dizini okunur.
            ownStamps().thenAccept(mods -> {
                String canonical = FairPlayProof.canonicalStamped(mods, jarSha256());
                sender.sendPacket(new FairPlayPayloads.Report(canonical, FairPlayProof.sign(nonce, canonical)));
            });
        });
    }

    private static CompletableFuture<List<FairPlayStamps.ReportMod>> own;

    /** Bu oyunun yüklü modlarının damgaları (oturum başına bir kez, arka planda). Hem konuk hem dünya sahibi kullanır. */
    static synchronized CompletableFuture<List<FairPlayStamps.ReportMod>> ownStamps() {
        if (own == null) own = CompletableFuture.supplyAsync(FairPlay::computeStamps, r -> {
            Thread t = new Thread(r, "PPL-FairPlay-Stamp");
            t.setDaemon(true);
            t.setPriority(Thread.MIN_PRIORITY);
            t.start();
        });
        return own;
    }

    private static List<FairPlayStamps.ReportMod> computeStamps() {
        List<FairPlayStamps.ReportMod> out = new ArrayList<>();
        long t0 = System.nanoTime();
        for (ModContainer m : FabricLoader.getInstance().getAllMods()) {
            String id = m.getMetadata().getId();
            if (!included(id)) continue;
            out.add(new FairPlayStamps.ReportMod(id, stampOf(m)));
        }
        LOG.info("[FairPlay] {} mod damgalandi ({} ms)", out.size(), (System.nanoTime() - t0) / 1_000_000);
        return out;
    }

    static ModStamp stampOf(ModContainer m) {
        try {
            if (m.getOrigin().getKind() == net.fabricmc.loader.api.metadata.ModOrigin.Kind.PATH) {
                for (Path p : m.getOrigin().getPaths())
                    if (Files.isRegularFile(p)) return ModStamp.ofJar(p);
            }
            ModStamp best = null;
            for (Path root : m.getRootPaths()) {
                ModStamp s = ModStamp.ofTree(root);
                if (best == null || s.size() > best.size()) best = s;
            }
            return best;
        } catch (Throwable e) {
            LOG.debug("damga alinamadi: " + m.getMetadata().getId(), e);
            return null;
        }
    }

    static boolean included(String id) {
        return !(id.equals("java") || id.equals("minecraft") || id.startsWith("fabric-"));
    }

    static List<String> modIds() {
        List<String> ids = new ArrayList<>();
        for (ModContainer m : FabricLoader.getInstance().getAllMods()) {
            String id = m.getMetadata().getId();
            if (!included(id)) continue;  // yerleşik / API modülleri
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
            ownStamps();  // v7.7: dünya sahibinin kendi mod damgaları (aynı modpack sorulmaz) arka planda hazırlanır
            byte[] nonce = FairPlayProof.nonce();
            pending.put(handler.getOwner().getId().toString(), nonce, System.currentTimeMillis());
            handler.addTask(new FairPlayTask(nonce));
        });
        ServerConfigurationNetworking.registerGlobalReceiver(FairPlayPayloads.Report.TYPE, (payload, ctx) -> {
            var handler = ctx.networkHandler();
            byte[] nonce = pending.take(handler.getOwner().getId().toString(), System.currentTimeMillis());
            // v6.4: imza + biçim birlikte denetlenir; biçim dışı liste (denetim karakteri, 1024'ten çok mod) reddedilir.
            // v7.7: liste damgalı olmalı (kimlik + içerik parmak izi). Eski HybridEngine'ler güncelleme mesajı alır.
            String canonical = payload.canonical();
            List<FairPlayStamps.ReportMod> mods = FairPlayPolicy.parseStampedReport(canonical);
            if (mods == null && FairPlayPolicy.parseReport(canonical) != null && FairPlayProof.verify(nonce, canonical, payload.mac())) {
                handler.disconnect(Component.literal(FairPlayStamps.OLD_CLIENT_MESSAGE));
                return;
            }
            if (mods == null || !FairPlayProof.verify(nonce, canonical, payload.mac())) {
                handler.disconnect(Component.literal(FairPlayPolicy.BAD_PROOF_MESSAGE));
                return;
            }
            var profile = handler.getOwner();
            FairPlayStamps.Decision d = StampBook.decide(mods, policy());
            if (!d.learn().isEmpty()) StampBook.learn(d.learn());
            if (!d.ban().isEmpty()) {
                LOG.info("[FairPlay] {} YASAKLANDI (hile damgasi): {}", profile.getName(), d.ban());
                StampBook.ban(ctx.server(), profile, d.ban());
                handler.disconnect(Component.literal(FairPlayStamps.banMessage(d.ban())));
                return;
            }
            if (!d.reject().isEmpty()) {
                LOG.info("[FairPlay] {} reddedildi: {}", profile.getName(), d.reject());
                handler.disconnect(Component.literal(FairPlayPolicy.rejectMessage(d.reject())));
                return;
            }
            if (!d.ask().isEmpty()) StampBook.queueQuestions(profile, d.ask());
            LOG.info("[FairPlay] {} kabul edildi ({} mod, {} soru)", profile.getName(), mods.size(), d.ask().size());
            handler.completeTask(FairPlayTask.KEY);
        });
        // v6.4: yapılandırmada kopan konuğun nonce'u hemen silinir (NonceBook ayrıca sınırlı ve süreli).
        ServerConfigurationConnectionEvents.DISCONNECT.register((handler, server) -> pending.forget(handler.getOwner().getId().toString()));
        ServerPlayConnectionEvents.DISCONNECT.register((handler, server) -> FairPlayGuard.forget(handler.getPlayer().getUUID()));
        ServerPlayConnectionEvents.JOIN.register((handler, sender, server) -> StampBook.askHost(server, handler.getPlayer().getUUID()));
        CommandRegistrationCallback.EVENT.register((dispatcher, registry, env) -> StampBook.registerCommand(dispatcher));
        ServerTickEvents.END_SERVER_TICK.register(FairPlayGuard::tick);
        AttackEntityCallback.EVENT.register((player, level, hand, entity, hit) ->
                FairPlayGuard.allowAttack(player, entity) ? InteractionResult.PASS : InteractionResult.FAIL);
    }
}
