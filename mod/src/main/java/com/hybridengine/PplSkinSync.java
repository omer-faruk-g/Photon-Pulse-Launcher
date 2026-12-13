package com.hybridengine;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import com.hybridengine.core.SafeNet;
import java.net.URI;
import java.net.URLEncoder;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.Duration;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import java.util.Properties;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;
import java.util.regex.Pattern;

import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import com.mojang.blaze3d.platform.NativeImage;

import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.client.multiplayer.PlayerInfo;
import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.client.renderer.texture.DynamicTexture;
import net.minecraft.client.resources.PlayerSkin;
import net.minecraft.resources.ResourceLocation;

/**
 * v3.5 PPL ↔ PPL görünüm: sunucudaki diğer oyuncuların adları arkadaş sunucusunda ({@code look.properties} hub=)
 * aranır; PPL ile görünüm yayınlamış olanların skini ve PPL pelerini bu istemcide gösterilir. Sunucu eklentisi
 * gerekmez; yalnızca HybridEngine modu olan oyuncular birbirini görür.
 *
 * Güvenlik: Mojang skini olan oyuncunun (textureUrl dolu) skini ve var olan pelerini asla değiştirilmez; yalnızca
 * varsayılan skin / pelerinsiz oyuncular etkilenir. Böylece bir ad, gerçek bir hesabın görünümünü taklit edemez.
 *
 * Performans: ağ ve PNG çözme arka planda (HttpClient async); doku kaydı ana iş parçacığında bir kez. Oyuncu listesi
 * 5 sn'de bir taranır, aynı ad en erken 10 dk sonra yeniden sorulur. Render yolunda (getSkin) yalnızca UUID ile
 * HashMap araması yapılır, tahsis yok.
 */
final class PplSkinSync {
    private PplSkinSync() {}

    private static final Pattern NAME = Pattern.compile("[A-Za-z0-9_]{3,16}");
    private static final Pattern SHA = Pattern.compile("[0-9a-f]{64}");
    private static final String[] CAPES = {"photon", "zumrut", "yakut", "gece", "obsidyen"};
    private static final int SCAN_TICKS = 100, BATCH = 50;
    private static final long REQUERY_MS = 10 * 60 * 1000L;

    /** Yayınlanmış görünüm (dokular kayıtlı). */
    private record Look(ResourceLocation skin, ResourceLocation cape, boolean slim) {}

    /** Oyuncu başına önbellek: orijinal PlayerSkin değişmedikçe aynı sonuç döner. */
    private static final class Entry {
        final Look look;
        PlayerSkin original, result;
        Entry(Look look) { this.look = look; }
    }

    private static Path dir, lookFile;
    private static String hub = "";
    private static HttpClient http;
    private static ClientPacketListener seen;
    private static int ticks;
    private static volatile boolean inFlight;
    private static final Map<String, Long> asked = new HashMap<>();                // ad (küçük) -> son sorgu
    private static final Map<UUID, Entry> byPlayer = new ConcurrentHashMap<>();
    private static final Map<String, ResourceLocation> skinTex = new ConcurrentHashMap<>();  // sha -> doku
    private static final Map<String, ResourceLocation> capeTex = new HashMap<>();

    static void init(Path hybridDir) {
        dir = hybridDir;
        lookFile = hybridDir.resolve("look.properties");
    }

    static void tick(Minecraft mc) {
        ClientPacketListener conn = mc.getConnection();
        if (conn == null || dir == null) {
            if (seen != null) reset();
            return;
        }
        if (conn != seen) {  // yeni bağlantı: ayar yeniden okunur
            reset();
            seen = conn;
            hub = readHub();
        }
        if (hub.isEmpty() || mc.isLocalServer() || inFlight || ++ticks % SCAN_TICKS != 0) return;
        UUID self = mc.getUser().getProfileId();
        long now = System.currentTimeMillis();
        Map<String, UUID> want = new HashMap<>();
        for (PlayerInfo info : conn.getOnlinePlayers()) {
            UUID id = info.getProfile().getId();
            String name = info.getProfile().getName();
            if (id == null || id.equals(self) || name == null || !NAME.matcher(name).matches()) continue;
            String key = name.toLowerCase(Locale.ROOT);
            Long last = asked.get(key);
            if (last != null && now - last < REQUERY_MS) continue;
            want.put(key, id);
            if (want.size() >= BATCH) break;
        }
        if (want.isEmpty()) return;
        for (String k : want.keySet()) asked.put(k, now);
        query(mc, want);
    }

    private static void reset() {
        seen = null;
        ticks = 0;
        asked.clear();
        byPlayer.clear();  // kayıtlı dokular (skinTex) oturum boyunca yeniden kullanılır
    }

    private static String readHub() {
        Properties p = new Properties();
        try (var r = Files.newBufferedReader(lookFile, StandardCharsets.UTF_8)) {
            p.load(r);
        } catch (IOException e) {
            return "";
        }
        String h = p.getProperty("hub", "").trim();
        while (h.endsWith("/")) h = h.substring(0, h.length() - 1);
        return h.startsWith("https://") ? h : "";
    }

    private static HttpClient http() {
        if (http == null)
            http = HttpClient.newBuilder().connectTimeout(Duration.ofSeconds(8)).followRedirects(HttpClient.Redirect.NEVER).build();
        return http;
    }

    private static HttpRequest get(String url) {
        return HttpRequest.newBuilder(URI.create(url)).timeout(Duration.ofSeconds(15))
                .header("User-Agent", "PhotonPulseLauncher-HybridEngine/3.5").GET().build();
    }

    private static void query(Minecraft mc, Map<String, UUID> want) {
        String names = URLEncoder.encode(String.join(",", want.keySet()), StandardCharsets.UTF_8);
        final String base = hub;
        inFlight = true;
        // v6.2: yanıt gövdesi sınırlı (kötü niyetli hub belleği dolduramaz)
        http().sendAsync(get(base + "/ppl/v1/skins?names=" + names), SafeNet.limitedString(256 * 1024))
                .thenAccept(r -> {
                    if (r.statusCode() != 200 || r.body() == null) return;
                    for (JsonElement e : JsonParser.parseString(r.body()).getAsJsonObject().getAsJsonArray("skins")) {
                        JsonObject o = e.getAsJsonObject();
                        String name = str(o, "name").toLowerCase(Locale.ROOT), sha = str(o, "skinSha256");
                        UUID id = want.get(name);
                        if (id == null || !SHA.matcher(sha).matches()) continue;
                        boolean slim = "slim".equals(str(o, "model"));
                        String cape = str(o, "capeId");
                        fetchSkin(mc, base, sha, tex -> byPlayer.put(id, new Entry(new Look(tex, capeTexture(cape), slim))));
                    }
                })
                .exceptionally(t -> {
                    HybridEngineClient.LOG.debug("PPL gorunum sorgusu basarisiz: {}", t.toString());
                    return null;
                })
                .whenComplete((v, t) -> inFlight = false);
    }

    private static String str(JsonObject o, String k) {
        JsonElement e = o.get(k);
        return e != null && e.isJsonPrimitive() ? e.getAsString() : "";
    }

    /** Skin dokusu: önbellekte yoksa indirilir, ana iş parçacığında kaydedilir. */
    private static void fetchSkin(Minecraft mc, String base, String sha, java.util.function.Consumer<ResourceLocation> done) {
        ResourceLocation have = skinTex.get(sha);
        if (have != null) {
            done.accept(have);
            return;
        }
        http().sendAsync(get(base + "/ppl/v1/skin/" + sha + ".png"), SafeNet.limited(SafeNet.MAX_SKIN_PNG))
                .thenAccept(r -> {
                    byte[] png = r.body();
                    // v6.2: çözmeden önce IHDR boyutu (64x64/64x32) ve içerik özeti (istenen sha) denetlenir:
                    // sıkıştırma bombası ya da başka bir görüntü doku olarak yüklenemez.
                    if (r.statusCode() != 200 || !SafeNet.safeSkinPng(png, sha)) return;
                    mc.execute(() -> {
                        try {
                            NativeImage img = NativeImage.read(new ByteArrayInputStream(png));
                            if (img.getWidth() != 64 || img.getHeight() != 64) {  // launcher hep 64x64 yayınlar
                                img.close();
                                return;
                            }
                            ResourceLocation loc = ResourceLocation.fromNamespaceAndPath("hybridengine", "ppl/" + sha);
                            mc.getTextureManager().register(loc, new DynamicTexture(() -> "ppl skin " + sha, img));
                            skinTex.put(sha, loc);
                            done.accept(loc);
                        } catch (IOException e) {
                            HybridEngineClient.LOG.debug("PPL skin okunamadi: {}", e.toString());
                        }
                    });
                });
    }

    /** PPL pelerini: launcher'ın yazdığı hybridengine/capes/<anahtar>.png (yalnızca bilinen anahtarlar). */
    private static synchronized ResourceLocation capeTexture(String key) {
        boolean known = false;
        for (String c : CAPES) known |= c.equals(key);
        if (!known) return null;
        if (capeTex.containsKey(key)) return capeTex.get(key);
        ResourceLocation loc = null;
        Path p = dir.resolve("capes").resolve(key + ".png");
        try (var in = Files.newInputStream(p)) {
            NativeImage img = NativeImage.read(in);
            ResourceLocation l = ResourceLocation.fromNamespaceAndPath("hybridengine", "ppl_cape/" + key);
            Minecraft.getInstance().execute(() ->
                    Minecraft.getInstance().getTextureManager().register(l, new DynamicTexture(() -> "ppl cape " + key, img)));
            loc = l;
        } catch (IOException e) {
            HybridEngineClient.LOG.debug("PPL pelerini yok: {}", p);
        }
        capeTex.put(key, loc);
        return loc;
    }

    /** getSkin dönüşü (yerel olmayan oyuncular). */
    static PlayerSkin apply(AbstractClientPlayer p, PlayerSkin original) {
        if (byPlayer.isEmpty()) return original;
        Entry e = byPlayer.get(p.getUUID());
        if (e == null) return original;
        if (e.result == null || e.original != original) {
            Look l = e.look;
            boolean ownSkin = original.textureUrl() != null;  // Mojang skini: dokunulmaz
            boolean ownCape = original.capeTexture() != null;
            if (ownSkin && (ownCape || l.cape() == null)) {
                e.original = e.result = original;
                return original;
            }
            e.original = original;
            e.result = new PlayerSkin(ownSkin ? original.texture() : l.skin(), original.textureUrl(),
                    ownCape || l.cape() == null ? original.capeTexture() : l.cape(),
                    ownCape || l.cape() == null ? original.elytraTexture() : l.cape(),
                    ownSkin ? original.model() : (l.slim() ? PlayerSkin.Model.SLIM : PlayerSkin.Model.WIDE), original.secure());
        }
        return e.result;
    }

}
