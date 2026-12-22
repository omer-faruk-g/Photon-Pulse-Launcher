package com.hybridengine;

import java.io.IOException;
import java.io.Reader;
import java.io.Writer;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Properties;

import com.hybridengine.core.PlayerLodPolicy;
import com.hybridengine.hud.HudConfig;
import com.hybridengine.hud.PvpHud;
import com.hybridengine.hud.SelfTestHud;
import com.hybridengine.render.RenderScale;

import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientLifecycleEvents;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.keybinding.v1.KeyBindingHelper;
import net.fabricmc.fabric.api.client.rendering.v1.HudRenderCallback;
import net.fabricmc.fabric.api.client.rendering.v1.WorldRenderEvents;
import net.fabricmc.fabric.api.client.rendering.v1.hud.HudElementRegistry;
import net.fabricmc.loader.api.FabricLoader;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.KeyMapping;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.network.chat.Component;
import net.minecraft.resources.ResourceLocation;

import org.lwjgl.glfw.GLFW;

import com.hybridengine.core.Log;

/**
 * İstemci giriş noktası: engine.dll'i yükler, LuaJIT'i başlatır, OS/sürücü ayarlarını yapar, HUD çizer.
 * LOD döngüsü: her kare süresi SpscRing'e yazılır -> native worker + controller.lua LOD seçer -> LodApplier uygular.
 */
public final class HybridEngineClient implements ClientModInitializer {
    public static final Log LOG = Log.get("HybridEngine");
    /** Launcher ile ortak sürüm etiketi (launch.h kLauncherName + kLauncherVersion). */
    public static final String PPL_TAG = com.hybridengine.core.Version.PPL_TAG;

    private static final double DEFAULT_TARGET_MS = 0.28;  // 3500 FPS
    private static final int UNLIMITED_FPS = 260;           // vanilla kaydırıcının "Sınırsız" değeri
    private static final long HUD_PERIOD_NS = 250_000_000L; // HUD 4 Hz: saniyede 4 kısa String, kare başına tahsis yok
    private static final String DEFAULT_BG_ECO = "chrome.exe,msedge.exe,discord.exe,spotify.exe,steamwebhelper.exe";
    // Oyun modu (bg.gameMode=true): oyun öndeyken askıya alınan tarayıcı / başlatıcı / güncelleyiciler. Oyun önden
    // çıkınca, kapanınca ya da çöküşten sonraki açılışta hepsi geri çözülür (native bgthrottle). Ses çalan süreçler
    // (WASAPI etkin oturum) native tarafta atlanır.
    private static final String GAME_MODE_SUSPEND = "chrome.exe,msedge.exe,firefox.exe,opera.exe,brave.exe,vivaldi.exe,"
            + "epicgameslauncher.exe,epicwebhelper.exe,battle.net.exe,galaxyclient.exe,eadesktop.exe,ubisoftconnect.exe,"
            + "onedrive.exe,googleupdate.exe,microsoftedgeupdate.exe";
    // Asla askıya alınmaz (oyun modu ya da bg.suspend listesinde olsa bile): müzik uygulamaları. Linux adları
    // ".exe"siz eşleşir (native taraf soneki atar); pipewire / pulseaudio / wireplumber native tarafta zaten yasak.
    private static final String NEVER_SUSPEND = "spotify.exe,applemusic.exe,itunes.exe,vlc.exe,foobar2000.exe,"
            + "musicbee.exe,aimp.exe,winamp.exe,deezer.exe,tidal.exe,discord.exe,"
            + "rhythmbox,audacious,strawberry,clementine,elisa,lollypop,amarok,quodlibet,deadbeef,mpv,cmus,mpd,"
            + "tauon,harmonoid,cider,easyeffects";

    // Native taraf bu belleğe işaretçi tutar: GC toplamasın diye statik güçlü referans.
    private static ByteBuffer shared;
    private static String hudText = "";
    private static String hudBase = "";
    private static String gpuName = "";
    private static final StringBuilder hudSb = new StringBuilder(160);
    private static long hudNextNs;
    private static String hudLine2 = "";
    private static String hudLine3 = "";
    private static String hudStats = "";
    private static int hudFps = -2, hudShown = -2;  // son çizilen sade satırın değerleri (değişmezse yeniden kurulmaz)
    // hud.detailed=true: ayrıntılı satırlar F3 kapalıyken de çizilir. Varsayılan false: yalnızca "FPS: N".
    private static boolean hudDetailed;
    // v3.3: launcher'daki "FPS Sayacı" kutucuğu (hud.fps). Kapalıyken sade "FPS: N" satırı çizilmez (hata metni çizilir).
    private static boolean hudFpsOn = true;
    /** v3.3: HybridEngine satırlarının altındaki ilk boş satır (PvpHud CPS/Ping satırlarını buradan çizer). */
    public static int hudNextY = 4;
    /** v7.4: ana bloğun sol kenarı (düzenleyicide taşınabilir; varsayılan 4). */
    public static int hudX = 4;
    private static boolean hudBackendOn;
    // Kare istatistikleri (native 2 s'lik pencere). Dizi bir kez ayrılır; okuma seqlock, tahsissiz.
    private static final float[] stats = new float[NativeBridge.STAT_COUNT];
    private static final int STATS_LOG_EVERY_SEQ = 10;  // seq pencere başına +2: 5 pencere = 10 s'de bir log
    private static int statsLoggedSeq;

    // LOD kontrolcüsü: halka (render thread -> native worker) ve worker'ın yazdığı durum. Statik: GC toplamasın.
    private static SpscRing ring;
    private static ByteBuffer ctlState;
    private static final LodApplier lod = new LodApplier();
    private static double targetMs = DEFAULT_TARGET_MS;
    private static long lastFrameNs;
    private static boolean ctlFailed;
    private static boolean probed;
    // Arka plan süreç kısıcı (madde 13) ayarları: yalnızca açılışta okunur.
    private static boolean bgEnabled = true, bgRunning;
    private static String bgEco = DEFAULT_BG_ECO, bgSuspend = "";
    private static final long[] packetDelta = new long[PacketStats.COUNT];

    @Override
    public void onInitializeClient() {
        Path dir = FabricLoader.getInstance().getGameDir().resolve("hybridengine");
        HiZ.renderThread = Thread.currentThread();
        try {
            Path dll = NativeBridge.extractAndLoad(dir);
            shared = NativeBridge.allocateShared();
            int rc = NativeBridge.init(shared);
            hudText = NativeBridge.readHud(shared);
            if (rc != 0) {
                LOG.error("engine.dll init hata kodu {}: {}", rc, hudText);
                return;
            }
            LOG.info("{} | {} (dll: {})", PPL_TAG, hudText, dll);
            hudBase = hudText;
            logHwBoost(NativeBridge.hwBoost());  // onInitializeClient Render thread'inde çalışır
            targetMs = loadConfig(dir.resolve("hybridengine.properties"));
            startController();
            EntityCuller.init();
            if (bgEnabled) startBackgroundThrottle(dir);
        } catch (Throwable t) {  // UnsatisfiedLinkError dahil: oyun çökmesin, nedeni loglansın
            LOG.error("Hibrit motor yuklenemedi", t);
            hudText = "Hibrit Motor YUKLENEMEDI";
        }

        try {  // v7.1 hibrit Vulkan arazi: seçim + Safe-Boot (cihaz ilk karede, GL bağlamıyla açılır)
            if (shared != null) com.hybridengine.vkt.VktTerrain.init(dir);
            HardwareWatch.init(dir.resolve("hybridengine.properties"));  // pil/ısı/uyarlanır FPS/düşük RAM/darboğaz
            ClientTickEvents.END_CLIENT_TICK.register(HardwareWatch::tick);
            WorldRenderEvents.START.register(ctx -> HardwareWatch.worldStart());
            WorldRenderEvents.LAST.register(ctx -> HardwareWatch.worldEnd());
        } catch (Throwable t) {
            LOG.error("Hibrit Vulkan hazirlanamadi", t);
        }
        try {  // 7.5 Uzak Ufuk (kapalıyken hiçbir olay kaydedilmez)
            com.hybridengine.horizon.Horizon.init(dir);
        } catch (Throwable t) {
            LOG.error("Uzak Ufuk baslatilamadi", t);
        }
        LauncherInstaller.init(dir);  // motor yüklenemese de skin + tek seferlik launcher önerisi çalışır
        // v3.3 PvP HUD: yalnızca işaretli modüller (hepsi kapalıysa hud paketinden hiçbir sınıf yüklenmez).
        HudConfig hud = HudConfig.get();
        hudFpsOn = hud.fps;
        hudBackendOn = com.hybridengine.core.CoreConfig.get().hudBackend;  // v5.0 "Backend: OpenGL" satırı
        if (hud.any()) PvpHud.init(hud);
        try {  // v7.4 genişletilmiş HUD + sürükle-bırak düzenleyici (sağ Shift)
            com.hybridengine.hud.ExtraHud.init(com.hybridengine.core.CoreConfig.get().hud, dir.resolve("hybridengine.properties"));
        } catch (Throwable t) {
            LOG.error("Genisletilmis HUD baslatilamadi", t);
        }
        if (Boolean.getBoolean("hybridengine.selftest.hud")) SelfTestHud.start(hud);  // SelfTestHud.ON (sınıf yüklenmesin)
        PplAccounts.init();  // ana menü hesap butonu (yalnızca PPL ile açıldıysa)
        try {  // v7.3 Müzik Merkezi: launcher köprüsü (music.port yoksa hiçbir şey kaydedilmez)
            com.hybridengine.hud.MusicOverlay.init(dir.resolve("hybridengine.properties"));
        } catch (Throwable t) {
            LOG.error("Muzik koprusu baslatilamadi", t);
        }
        try {  // v6.3 PPL Fair-Play: yalnızca LAN'a açılan dünyada ve anahtar açıkken iş yapar
            com.hybridengine.fairplay.FairPlay.init(dir);
        } catch (Throwable t) {
            LOG.error("PPL Fair-Play baslatilamadi", t);
        }
        // v4.0 çekirdek özellikleri: kısa komutlar, Mod FPS Analizi, kart tuşu (F9). CPS bu sürümde mixin sayacından.
        com.hybridengine.core.Features.init(new LegacyHost(), false);
        ClientTickEvents.END_CLIENT_TICK.register(client -> com.hybridengine.core.Features.tick());

        // 6.2: F8 kare üretimi aç/kapa (config yalnızca açılış değerini verir).
        KeyMapping frameGenKey = KeyBindingHelper.registerKeyBinding(
                new KeyMapping("key.hybridengine.framegen", GLFW.GLFW_KEY_F8, "key.categories.hybridengine"));
        ClientTickEvents.END_CLIENT_TICK.register(client -> {
            while (frameGenKey.consumeClick()) {
                boolean on = FrameGen.toggle();
                String msg = FrameGen.unavailable() ? "Kare uretimi bu GPU/surucude kullanilamiyor (log)"
                        : on ? "Kare uretimi ACIK x" + FrameGen.factor
                                + (client.options.enableVsync().get() || PresentCap.active()
                                ? " (FPS ekran Hz'inin altina dusunce devreye girer)" : "")
                        : "Kare uretimi KAPALI";
                LOG.info(msg);
                if (client.player != null) client.player.displayClientMessage(Component.literal(msg), true);
            }
        });

        HudElementRegistry.addLast(
                ResourceLocation.fromNamespaceAndPath("hybridengine", "status"),
                HybridEngineClient::renderHud);
        // addLast vanilla'nın son öğesine (altyazılar) bağlıdır ve F1'de (hideGui) çizilmez. Ultra benchmark açıkken
        // sayaç F1'de de görünsün: Gui.render sonu (hideGui yolunda da çalışır). Normal F1 görüntüsü temiz kalır.
        // 7.6 PPL filigranı da burada: Gui.render sonu, F1'de de çizilir (videoya gömülsün). Ek dinleyici kaydedilmez.
        final boolean watermark = hud.watermark;
        HudRenderCallback.EVENT.register((g, delta) -> {
            if (RenderScale.skyOnly && Minecraft.getInstance().options.hideGui) renderHud(g, delta);
            if (watermark) com.hybridengine.core.Watermark.draw(g::fill, g.guiHeight());
        });
        if (shared != null) {  // engine.dll yüklü
            WorldRenderEvents.END.register(ctx -> {
                long t0 = FrameProfile.ON ? System.nanoTime() : 0;
                onFrame();
                if (FrameProfile.ON) FrameProfile.nested(FrameProfile.BRIDGE, FrameProfile.WORLD, t0);
            });
            ClientTickEvents.END_CLIENT_TICK.register(HybridEngineClient::onTick);  // ana menüde de çalışır
        }
        ClientLifecycleEvents.CLIENT_STOPPING.register(client -> {
            com.hybridengine.vkt.VktTerrain.shutdown();  // v7.1: pipeline önbelleği + Safe-Boot bayrağı
            lod.restore(client.options);  // kullanıcının ayarları bizim düşürdüğümüz değerlerle kalmasın
            restoreSessionRenderDistance(client);  // LOD geri yüklendikten sonra: kaydedilen dosyada düşük değer kalmaz
            if (shared != null) {  // worker'ı durdurur, öncelik/zamanlayıcıyı geri bırakır
                int m = NativeBridge.shutdown();
                LOG.info("hwRestore maske=0x{} | timeEndPeriod(1):{} zamanlayici 0.5ms:{} oncelik:{}",
                        Integer.toHexString(m), (m & NativeBridge.HW_PERIOD) != 0,
                        (m & NativeBridge.HW_TIMER) != 0, (m & NativeBridge.HW_PRIORITY) != 0);
            }
        });
    }

    private static void logHwBoost(int m) {
        LOG.info("hwBoost maske=0x{} | oncelik HIGH:{} thread HIGHEST:{} hizli cekirdek ipucu:{} guc kisitlamasi kapali:{} "
                        + "zamanlayici 0.5ms:{} timeBeginPeriod(1):{}", Integer.toHexString(m),
                (m & NativeBridge.HW_PRIORITY) != 0, (m & NativeBridge.HW_THREAD) != 0, (m & NativeBridge.HW_CORE) != 0,
                (m & NativeBridge.HW_NO_THROTTLE) != 0, (m & NativeBridge.HW_TIMER) != 0,
                (m & NativeBridge.HW_PERIOD) != 0);
    }

    // Arka plan kısıcıyı başlatır; önceki çalışmadan (çökme) kalan kısıtları geri alır.
    private static void startBackgroundThrottle(Path dir) {
        boolean linux = NativeBridge.nativeResource().endsWith(".so");
        int rc = NativeBridge.bgStart(bgEco, bgSuspend, dir.resolve("bg_state.txt").toString(), ctlState);
        if (rc == -3) {
            LOG.info("Arka plan kisici kapali: on plan penceresi okunamiyor (X11 yok / yalnizca Wayland)");
            return;
        }
        if (rc < 0) {
            LOG.error("Arka plan kisici baslatilamadi, hata kodu {}", rc);
            return;
        }
        bgRunning = true;
        LOG.info("Arka plan kisici: {} uygulama izleniyor ({} | askiya alma: {}){}", rc & 0xFF,
                linux ? "eco listesi Linux'ta uygulanmaz" : "EcoQoS: " + bgEco,
                bgSuspend.isEmpty() ? "-" : bgSuspend,
                (rc >> 8) > 0 ? " | onceki calismadan " + (rc >> 8) + " surec geri alindi" : "");
    }

    // Eksik anahtarı varsayılanla ekler; eklendiyse true (dosya yeniden yazılır).
    private static boolean def(Properties p, String key, String value) {
        if (p.getProperty(key) != null) return false;
        p.setProperty(key, value);
        return true;
    }

    // Virgüllü exe listesinden ikinci listedekileri çıkarır (büyük/küçük harf duyarsız). Yalnızca açılışta.
    private static String without(String list, String remove) {
        java.util.Set<String> rm = new java.util.HashSet<>();
        for (String r : remove.split(",")) if (!r.isBlank()) rm.add(r.trim().toLowerCase(java.util.Locale.ROOT));
        StringBuilder sb = new StringBuilder();
        for (String n : list.split(",")) {
            String t = n.trim();
            if (t.isEmpty() || rm.contains(t.toLowerCase(java.util.Locale.ROOT))) continue;
            if (sb.length() > 0) sb.append(',');
            sb.append(t);
        }
        return sb.toString();
    }

    private static String fmtBlocks(double d) {
        return d == Math.rint(d) ? Long.toString((long) d) : Double.toString(d);
    }

    private static boolean flag(Properties p, String key) {
        return !"false".equalsIgnoreCase(p.getProperty(key, "true").trim());
    }

    // hybridengine.properties: hedef, özellik anahtarları, arka plan kısıcı. Eksik anahtarlar varsayılanla eklenir.
    // Yalnızca başlangıçta (tahsis serbest).
    private static double loadConfig(Path cfg) {
        Properties p = new Properties();
        try {
            boolean exists = Files.isRegularFile(cfg);
            if (exists) {
                try (Reader r = Files.newBufferedReader(cfg)) {
                    p.load(r);
                }
            }
            boolean dirty = !exists;
            dirty |= def(p, "targetFrameMs", Double.toString(DEFAULT_TARGET_MS));
            dirty |= def(p, "feature.entityCull", "true");
            dirty |= def(p, "feature.tickFreeze", "true");
            dirty |= def(p, "feature.blockEntityCull", "true");
            dirty |= def(p, "feature.itemShadow", "true");
            dirty |= def(p, "feature.glint", "true");
            dirty |= def(p, "feature.particles", "true");
            dirty |= def(p, "feature.leafCull", "true");
            dirty |= def(p, "feature.soundLimit", "true");
            dirty |= def(p, "feature.packetStats", "true");
            dirty |= def(p, "feature.farFlatLight", "true");
            dirty |= def(p, "feature.hiz", "false");  // A/B: acik 157-318 vs kapali 310-381 FPS
            dirty |= def(p, "feature.farFlatTexture", "true");
            dirty |= def(p, "farFlatTexture.distance", "24");
            dirty |= def(p, "feature.playerCull", "true");
            dirty |= def(p, "feature.playerParticles", "true");
            dirty |= def(p, "playerParticles.self", "false");
            dirty |= def(p, "playerParticles.packets", "true");
            dirty |= def(p, "feature.capeFreeze", "true");
            dirty |= def(p, "feature.playerLod", "true");
            dirty |= def(p, "playerLod.detail", fmtBlocks(PlayerLodPolicy.DEFAULT_DETAIL));
            dirty |= def(p, "playerLod.name", fmtBlocks(PlayerLodPolicy.DEFAULT_NAME));
            dirty |= def(p, "playerLod.shadow", fmtBlocks(PlayerLodPolicy.DEFAULT_SHADOW));
            dirty |= def(p, "framegen.enabled", "true");
            dirty |= def(p, "framegen.factor", "3");
            dirty |= def(p, "present.limit", "auto");  // 0 kapali, auto = ekran Hz, sayi = Hz (A/B: 657-1097 vs 277-590 FPS)
            dirty |= def(p, "feature.graphLock", "true");
            dirty |= def(p, "bg.enabled", "true");
            dirty |= def(p, "bg.ecoqos", DEFAULT_BG_ECO);
            dirty |= def(p, "bg.suspend", "");
            dirty |= def(p, "bg.gameMode", "false");
            dirty |= def(p, "bg.whitelist", "");
            dirty |= def(p, "hud.detailed", "false");
            dirty |= def(p, "hud.fps", "true");
            dirty |= def(p, "hud.cps", "false");
            dirty |= def(p, "hud.ping", "false");
            dirty |= def(p, "hud.zoom", "false");
            dirty |= def(p, "hud.zoomKey", "C");
            dirty |= def(p, "hud.zoomFactor", "4");
            dirty |= def(p, "gpu.profile", "auto");
            dirty |= def(p, "texture.compress", "auto");      // 7.5 BC7 + VRAM butcesi (auto: buyuk atlaslar)
            dirty |= def(p, "feature.beInstancing", "true");  // 7.5 kapali sandiklar tek cizimde (instanced)
            dirty |= def(p, "feature.itemClump", "true");     // 7.5 ayni yerde yigilmis esya/XP kure cizim siniri
            dirty |= def(p, "feature.mobLod", "true");        // 7.5 uzak moblarda zirh/eldeki esya/isim/golge
            dirty |= def(p, "feature.mobInstancing", "true");   // 7.8 mob govdeleri GPU instancing
            dirty |= def(p, "feature.parallelExtract", "true"); // 7.8 varlik durumlari birkac cekirdekte
            if (dirty) {
                AtomicProps.store(cfg, p, "HybridEngine | targetFrameMs: LOD hedefi (ms; 0.28 = 3500 FPS, 6.94 = 144, 16.67 = 60)"
                        + " | feature.*: true/false | bg.ecoqos: oyun ondeyken EcoQoS + dusuk oncelik verilecek exe'ler"
                        + " | bg.suspend: tamamen askiya alinacak exe'ler | bg.gameMode: true = oyun ondeyken tarayici/baslatici/guncelleyiciler askiya (ses calanlar ve muzik haric) | bg.whitelist: asla askiya alinmayacak exe'ler"
                        + " | feature.playerCull: gorunmeyen (kamera disi / duvar arkasi) diger oyuncular cizilmez"
                        + " | feature.playerParticles: oyuncu kaynakli parcaciklar kesilir (playerParticles.self: kendi parcaciklarin da,"
                        + " playerParticles.packets: sunucunun oyuncu yanina gonderdigi parcaciklar da)"
                        + " | feature.capeFreeze: pelerin ve elytra sabit pozda"
                        + " | feature.playerLod: uzak oyuncularda playerLod.detail blok otesi pelerin/saplanmis ok/papagan,"
                        + " playerLod.name otesi isim etiketi + skor satiri, playerLod.shadow otesi golge cizilmez"
                        + " (blok, 0 = o kural kapali; model, zirh ve eldeki esya her zaman cizilir)"
                        + " | hud.detailed: true = ayrintili istatistikler F3 kapaliyken de cizilir"
                        + " | hud.fps/cps/ping/zoom: PvP HUD modulleri (launcher Oyna > HUD Modulleri yazar; kapali modul oyuna"
                        + " hic yuklenmez) | hud.zoomKey: A-Z, 0-9, F1-F12, LEFT_ALT, MOUSE4 ... | hud.zoomFactor: 1.5-50"
                        + " | gpu.profile: auto = ureticiye ozel guvenli varsayilanlar, off = yalnizca algila (GL hata kalkani her zaman acik)"
                        + " | texture.compress: auto = buyuk doku paketlerinde blok atlasi BC7 (VRAM 4'te 1), on = her zaman, off = hic"
                        + " | feature.beInstancing: kapali sandik/ender sandigi tek GPU cizimiyle (acilan sandik vanilla)"
                        + " | feature.itemClump: ayni blokta yigilmis yer esyasi ve XP kuresinden en cok birkac tanesi cizilir"
                        + " | feature.mobLod: uzak moblarda zirh, eldeki esya, isim etiketi ve golge cizilmez (oyuncular haric)"
                        + " | feature.mobInstancing: ayni model ve dokudaki mob govdeleri tek GPU cizimiyle (katmanlar vanilla)"
                        + " | feature.parallelExtract: kalabalik sahnede vanilla mob render durumlari birkac cekirdekte hazirlanir");
            }
            hudDetailed = flag(p, "hud.detailed");
            GpuProfile.auto = !"off".equalsIgnoreCase(p.getProperty("gpu.profile", "auto").trim());
            HybridFlags.entityCull = flag(p, "feature.entityCull");
            HybridFlags.tickFreeze = flag(p, "feature.tickFreeze");
            HybridFlags.blockEntityCull = flag(p, "feature.blockEntityCull");
            HybridFlags.itemShadow = flag(p, "feature.itemShadow");
            HybridFlags.glint = flag(p, "feature.glint");
            HybridFlags.particles = flag(p, "feature.particles");
            HybridFlags.leafCull = flag(p, "feature.leafCull");
            HybridFlags.soundLimit = flag(p, "feature.soundLimit");
            HybridFlags.packetStats = flag(p, "feature.packetStats");
            AtlasCompressor.mode = com.hybridengine.core.TexturePolicy.parse(p.getProperty("texture.compress", "auto"));
            HybridFlags.beInstancing = flag(p, "feature.beInstancing");
            HybridFlags.itemClump = flag(p, "feature.itemClump");
            HybridFlags.mobLod = flag(p, "feature.mobLod");
            HybridFlags.mobInstancing = flag(p, "feature.mobInstancing");
            ParallelExtract.enabled = flag(p, "feature.parallelExtract");
            HybridFlags.farFlatLight = flag(p, "feature.farFlatLight");
            HybridFlags.hiz = flag(p, "feature.hiz");
            HybridFlags.farFlatTexture = flag(p, "feature.farFlatTexture");
            HybridFlags.playerCull = flag(p, "feature.playerCull");
            HybridFlags.playerParticles = flag(p, "feature.playerParticles");
            HybridFlags.playerParticlesSelf = "true".equalsIgnoreCase(p.getProperty("playerParticles.self", "false").trim());
            HybridFlags.playerParticlesPackets = flag(p, "playerParticles.packets");
            HybridFlags.capeFreeze = flag(p, "feature.capeFreeze");
            HybridFlags.playerLod = flag(p, "feature.playerLod");
            PlayerLodPolicy.configure(PlayerLodPolicy.parse(p.getProperty("playerLod.detail"), PlayerLodPolicy.DEFAULT_DETAIL),
                    PlayerLodPolicy.parse(p.getProperty("playerLod.name"), PlayerLodPolicy.DEFAULT_NAME),
                    PlayerLodPolicy.parse(p.getProperty("playerLod.shadow"), PlayerLodPolicy.DEFAULT_SHADOW));
            try {
                HybridFlags.farFlatTextureDist = Math.max(8f, Float.parseFloat(p.getProperty("farFlatTexture.distance", "24").trim()));
            } catch (NumberFormatException e) {
                HybridFlags.farFlatTextureDist = 24f;
            }
            FrameGen.enabled = "true".equalsIgnoreCase(p.getProperty("framegen.enabled", "true").trim());
            try {
                FrameGen.factor = Math.max(FrameGen.MIN_FACTOR, Math.min(FrameGen.MAX_FACTOR,
                        Integer.parseInt(p.getProperty("framegen.factor", "3").trim())));
            } catch (NumberFormatException e) {
                FrameGen.factor = 3;
            }
            String pl = p.getProperty("present.limit", "auto").trim();
            try {
                PresentCap.limit = "auto".equalsIgnoreCase(pl) ? -1 : Math.max(0, Integer.parseInt(pl));
            } catch (NumberFormatException e) {
                PresentCap.limit = 0;
            }
            PresentCap.reset();
            GraphLock.enabled = flag(p, "feature.graphLock");
            bgEnabled = flag(p, "bg.enabled");
            bgEco = p.getProperty("bg.ecoqos", DEFAULT_BG_ECO).trim();
            bgSuspend = p.getProperty("bg.suspend", "").trim();
            if (flag(p, "bg.gameMode")) bgSuspend = bgSuspend.isEmpty() ? GAME_MODE_SUSPEND : GAME_MODE_SUSPEND + "," + bgSuspend;
            bgSuspend = without(bgSuspend, NEVER_SUSPEND + "," + p.getProperty("bg.whitelist", ""));
            LOG.info("Ozellikler | entityCull {} tickFreeze {} blockEntityCull {} itemShadow {} glint {} particles {}"
                            + " leafCull {} soundLimit {} packetStats {} | oyuncu: cull {} parcacik {} (kendi {} paket {}) pelerin {} lod {}"
                            + " | bg {}", HybridFlags.entityCull,
                    HybridFlags.tickFreeze, HybridFlags.blockEntityCull, HybridFlags.itemShadow, HybridFlags.glint,
                    HybridFlags.particles, HybridFlags.leafCull, HybridFlags.soundLimit, HybridFlags.packetStats,
                    HybridFlags.playerCull, HybridFlags.playerParticles, HybridFlags.playerParticlesSelf,
                    HybridFlags.playerParticlesPackets, HybridFlags.capeFreeze, HybridFlags.playerLod, bgEnabled);
            double v = Double.parseDouble(p.getProperty("targetFrameMs", Double.toString(DEFAULT_TARGET_MS)).trim());
            if (v > 0 && v < 1000) {
                LOG.info("LOD hedefi {} ms (~{} FPS) | {}", v, Math.round(1000 / v), cfg);
                return v;
            }
            LOG.warn("Gecersiz targetFrameMs={}, varsayilan {} ms", v, DEFAULT_TARGET_MS);
        } catch (IOException | NumberFormatException e) {
            LOG.warn("{} okunamadi, varsayilan {} ms: {}", cfg, DEFAULT_TARGET_MS, e.toString());
        }
        return DEFAULT_TARGET_MS;
    }

    private static void startController() {
        ring = new SpscRing(1024);
        ctlState = NativeBridge.allocateAligned(NativeBridge.CTL_BYTES);
        int rc = NativeBridge.controllerStart(ring.buffer(), ctlState);
        if (rc != 0) {
            LOG.error("LOD kontrolcusu baslatilamadi, hata kodu {}", rc);
            ring = null;
        }
    }

    // Render thread'i, her kare sonunda. Tahsis yok: push + acquire okuma; ayar yalnızca LOD değişince yazılır.
    /** Ultra Benchmark'ta renderLevel atlanan kare: WorldRenderEvents.END gelmez, kare sonu işi yine yapılır. */
    public static void levelSkipped() {
        if (shared != null) onFrame();
    }

    private static void onFrame() {
        EntityCuller.endFrame();  // AVX2 maskesi yalnızca bu kare için geçerliydi
        if (ring == null) return;
        long now = System.nanoTime();
        if (lastFrameNs != 0) ring.push(NativeBridge.REC_FRAME_MS, 0, (now - lastFrameNs) * 1e-6);
        lastFrameNs = now;
        if (ctlFailed) return;

        Minecraft mc = Minecraft.getInstance();
        HybridFlags.pressure = NativeBridge.pressure(ctlState);  // mixin'ler bir sonraki karede bunu kullanır
        if (!probed) renderProbe(mc);
        if (NativeBridge.controllerError(ctlState) != 0) {
            ctlFailed = true;
            lod.restore(mc.options);
            HybridFlags.pressure = 0;
            LOG.error("LOD kontrolcusu Lua hatasiyla durdu ({}); ayarlar geri yuklendi", NativeBridge.controllerError(ctlState));
            return;
        }
        int before = lod.applied();
        lod.frame(mc, NativeBridge.lod(ctlState));
        if (lod.baseChanged) {  // hedef: config; FPS sınırı açıksa sınırın altına inmez
            lod.baseChanged = false;
            int cap = mc.options.framerateLimit().get();
            double t = cap >= UNLIMITED_FPS ? targetMs : Math.max(targetMs, 1000.0 / cap);
            ring.push(NativeBridge.REC_TARGET_MS, 0, t);
        }
        report(mc, before);
        logStats(mc);
    }

    /** v7.1 HardwareWatch: son 2 s'lik kare istatistikleri (FPS, %1 düşük ms...). false: henüz yok/kontrolcü kapalı. */
    public static boolean frameStats(float[] out) {
        return ctlState != null && !ctlFailed && NativeBridge.readStats(ctlState, out) != 0;
    }

    private static int sessionRdOriginal = -1, sessionRdApplied = -1;

    /** v7.1 düşük RAM: görüş mesafesini yalnızca bu oturum için düşürür (çıkışta kullanıcının değeri geri yazılır). */
    public static void sessionRenderDistance(Minecraft mc, int rd) {
        if (sessionRdOriginal < 0) sessionRdOriginal = mc.options.renderDistance().get();
        mc.options.renderDistance().set(rd);
        sessionRdApplied = mc.options.renderDistance().get();
    }

    /**
     * Çıkışta kullanıcının görüş mesafesini geri yazar ve options.txt'ye kaydeder. Oyun oturum ortasında ayarları
     * kaydederse (herhangi bir ayar değişince) düşürülmüş değer dosyaya girer; kaydetmeden geri yazmak onu düzeltmezdi.
     * Kullanıcı oturumda mesafeyi kendisi değiştirdiyse onun seçimine dokunulmaz.
     */
    private static void restoreSessionRenderDistance(Minecraft mc) {
        if (sessionRdOriginal <= 0 || mc.options.renderDistance().get() != sessionRdApplied) return;
        mc.options.renderDistance().set(sessionRdOriginal);
        try {
            mc.options.save();
        } catch (Throwable t) {
            LOG.warn("Gorus mesafesi geri yazilamadi: {}", t.toString());
        }
    }

    // 10 s'de bir log satırı (önce/sonra karşılaştırması için). Kare başına yalnızca bir int okuması.
    private static void logStats(Minecraft mc) {
        int seq = NativeBridge.statsSeq(ctlState);
        if (seq == statsLoggedSeq || seq % STATS_LOG_EVERY_SEQ != 0) return;  // tek seq de burada elenir
        if (NativeBridge.readStats(ctlState, stats) == 0) return;
        statsLoggedSeq = seq;
        float low1 = stats[NativeBridge.STAT_LOW1];
        LOG.info("Kare istatistik (2 s) | FPS {} | p50 {} ms | p99 {} ms | 1% low {} FPS ({} ms) | max {} ms | LOD {} | RD {}"
                        + " | baski {}", Math.round(stats[NativeBridge.STAT_FPS]),
                String.format("%.2f", stats[NativeBridge.STAT_P50]), String.format("%.2f", stats[NativeBridge.STAT_P99]),
                low1 > 0 ? Math.round(1000 / low1) : 0, String.format("%.2f", low1),
                String.format("%.2f", stats[NativeBridge.STAT_MAX]), lod.applied(), mc.options.renderDistance().get(),
                HybridFlags.pressure);
        if (PresentCap.active()) {
            LOG.info("Sunum siniri (1 s) | gercek {} | ekrana giden {}", FrameGen.realPerSec, PresentCap.presentedPerSec);
        } else if (FrameGen.enabled) {
            LOG.info("Kare uretimi x{} (1 s) | gercek {} | sunulan {} | hizli donuste atlanan {}", FrameGen.factor,
                    FrameGen.realPerSec, FrameGen.shownPerSec, FrameGen.skipped);
            FrameGen.skipped = 0;
        }
        logPruning();
    }

    // 10 s'lik budama sayaçları (madde 3-12) + arka plan kısıcı; sonra sıfırlanır. 10 s'de bir tahsis serbest.
    private static void logPruning() {
        long packets = PacketStats.delta(packetDelta);
        StringBuilder pk = new StringBuilder(96);
        for (int i = 0; i < PacketStats.COUNT; i++) {
            if (packetDelta[i] == 0) continue;
            if (!pk.isEmpty()) pk.append(' ');
            pk.append(PacketStats.NAMES[i]).append('=').append(packetDelta[i] / 10);
        }
        LOG.info("Budama (10 s) | AVX2 kutu {} gizli {} | donuk tick {} | BE atlanan {} | parcacik {} (atlanan {}) | ses atlanan {}"
                        + " | BG kisilan {} askida {} | paket/s {} [{}] | duz isikli blok {} | Hi-Z test {} gizli {}"
                        + " cizilmeyen {} ertelenen rebuild {} | oyuncu gizli {} oyuncu parcacik atlanan {}",
                HybridFlags.cullBoxes, HybridFlags.cullHidden,
                HybridFlags.frozen, HybridFlags.beSkipped, HybridFlags.particleCount, HybridFlags.particlesDropped,
                HybridFlags.soundsDropped, NativeBridge.bgThrottled(ctlState), NativeBridge.bgSuspended(ctlState),
                packets / 10, pk, HybridFlags.farFlatBlocks.sumThenReset(), HybridFlags.hizTested,
                HybridFlags.hizHidden, HybridFlags.hizSkipped, HybridFlags.hizDeferred, HybridFlags.playerHidden,
                HybridFlags.playerParticlesDropped);
        HybridFlags.playerHidden = HybridFlags.playerParticlesDropped = 0;
        HybridFlags.cullBoxes = HybridFlags.cullHidden = HybridFlags.frozen = HybridFlags.beSkipped = 0;
        HybridFlags.particlesDropped = HybridFlags.soundsDropped = 0;
        HybridFlags.hizTested = HybridFlags.hizHidden = HybridFlags.hizSkipped = HybridFlags.hizDeferred = 0;
    }

    // İlk dünya karesinde bir kez: GL bağlamı bu thread'de açık. GPU adı + swap interval kontrolü.
    private static void renderProbe(Minecraft mc) {
        probed = true;
        GpuProfile.detect();
        boolean vsyncOff = !mc.options.enableVsync().get();
        int interval = NativeBridge.renderProbe(shared, vsyncOff);
        if (interval >= 0) {
            gpuName = NativeBridge.readHud(shared);
            int cut = gpuName.indexOf('/');  // "NVIDIA GeForce GTX 1660 Ti with Max-Q Design/PCIe/SSE2"
            if (cut > 0) gpuName = gpuName.substring(0, cut);
        }
        LOG.info("GPU: {} | swap interval={} (vsync {}){}", gpuName, interval, vsyncOff ? "kapali" : "acik",
                vsyncOff && interval > 0 ? " UYARI: surucu VSync'i zorluyor olabilir" : "");
    }

    // Dünyadan çıkınca (dünya render edilmez, onFrame çalışmaz) tabanı geri yükler.
    private static void onTick(Minecraft mc) {
        HybridFlags.tick++;  // ses sınırlayıcının tick penceresi
        PlayerFx.reset();    // istisnayla açık kalmış oyuncu parçacık kapsamı
        if (ring == null) return;
        int before = lod.applied();
        lod.tick(mc);
        report(mc, before);
    }

    private static void report(Minecraft mc, int before) {
        int after = lod.applied();
        if (after != before) {  // seyrek: yalnızca geçişte loglanır
            LOG.info("LOD {} -> {} | EMA {} ms | parcacik={} entityOlcek={} golge={} bulut={} RD={}", before, after,
                    String.format("%.2f", NativeBridge.emaMs(ctlState)), mc.options.particles().get(),
                    mc.options.entityDistanceScaling().get(), mc.options.entityShadows().get(),
                    mc.options.cloudStatus().get(), mc.options.renderDistance().get());
        }
    }

    // Sade satır: "FPS: N" ya da kare üretimi / sunum sınırı açıkken "FPS: N (Sunulan: M)".
    // Değerler değişmedikçe String yeniden kurulmaz (sabit FPS'te tahsis sıfır).
    private static void refreshSimple(Minecraft mc) {
        boolean hasStats = NativeBridge.statsSeq(ctlState) != 0;
        if (hasStats) NativeBridge.readStats(ctlState, stats);  // yazım anına denk gelirse önceki değerler kalır
        int fps = hasStats ? Math.round(stats[NativeBridge.STAT_FPS]) : mc.getFps();
        int shown = PresentCap.active() ? PresentCap.presentedPerSec : FrameGen.enabled ? FrameGen.shownPerSec : -1;
        if (fps == hudFps && shown == hudShown) return;
        hudFps = fps;
        hudShown = shown;
        StringBuilder sb = hudSb;
        sb.setLength(0);
        sb.append("FPS: ").append(fps);
        if (shown >= 0) sb.append(" (Sunulan: ").append(shown).append(')');
        hudText = sb.toString();
    }

    // Ayrıntılı satır 1: FPS | p50 / p99 | 1% low (en yavaş %1'in ortalaması) | max (hepsi aynı native pencereden).
    // Satır 2: LOD | hedef | RD | baskı | BG | GPU. Yalnızca F3 ya da hud.detailed=true iken, 4 Hz'de kurulur.
    // refreshSimple aynı tikte önce çalışır ve stats'ı zaten okumuştur.
    private static void refreshDetailed(Minecraft mc) {
        StringBuilder sb = hudSb;
        sb.setLength(0);
        if (NativeBridge.statsSeq(ctlState) == 0) {
            sb.append("FPS ").append(mc.getFps()).append(" | olculuyor...");  // ilk 2 s'lik pencere dolmadı
        } else {
            float low1 = stats[NativeBridge.STAT_LOW1];
            sb.append("FPS ").append(Math.round(stats[NativeBridge.STAT_FPS])).append(" | p50 ");
            appendMs(sb, stats[NativeBridge.STAT_P50]);
            sb.append(" / p99 ");
            appendMs(sb, stats[NativeBridge.STAT_P99]);
            sb.append(" ms | 1% low ").append(low1 > 0 ? Math.round(1000 / low1) : 0).append(" | max ");
            appendMs(sb, stats[NativeBridge.STAT_MAX]);
            sb.append(" ms");
        }
        hudStats = sb.toString();

        int l = lod.applied();
        sb.setLength(0);
        sb.append("LOD ").append(l).append('/').append(LodApplier.MAX_LOD).append(" (hedef ");
        appendMs(sb, targetMs);
        sb.append(" ms)");
        if (mc.level != null) {
            sb.append(" | RD ").append(mc.options.renderDistance().get()).append('/').append(lod.baseRenderDistance());
        }
        sb.append(" | baski ").append(HybridFlags.pressure);
        if (bgRunning) {
            sb.append(" | BG ").append(NativeBridge.bgThrottled(ctlState));
            int susp = NativeBridge.bgSuspended(ctlState);
            if (susp > 0) sb.append(" (").append(susp).append(" askida)");
        }
        if (!gpuName.isEmpty()) sb.append(" | ").append(gpuName);
        hudLine2 = sb.toString();

        if (PresentCap.active()) {  // sunum sınırı: oyun döngüsü / ekrana giden kare (son 1 s)
            sb.setLength(0);
            sb.append("Sunum siniri | gercek ").append(FrameGen.realPerSec).append(" | ekrana giden ")
                    .append(PresentCap.presentedPerSec);
            hudLine3 = sb.toString();
        } else if (FrameGen.enabled) {  // 6.2: gerçek / sunulan kare (son 1 s)
            sb.setLength(0);
            sb.append("Kare uretimi x").append(FrameGen.factor).append(" | gercek ").append(FrameGen.realPerSec)
                    .append(" | sunulan ").append(FrameGen.shownPerSec);
            if (FrameGen.idle()) sb.append(" | bekliyor (ekran hizinda)");
            hudLine3 = sb.toString();
        }
    }

    // 2 ondalık, tahsissiz (String.format her çağrıda Formatter üretir).
    private static void appendMs(StringBuilder sb, double ms) {
        long c = Math.round(ms * 100);
        sb.append(c / 100).append('.');
        long f = c % 100;
        if (f < 10) sb.append('0');
        sb.append(f);
    }

    private static void renderHud(GuiGraphics g, DeltaTracker delta) {
        com.hybridengine.core.Features.frame();  // v4.0: kare süresi (yalnızca analiz/kart açıksa iş yapar)
        Minecraft mc = Minecraft.getInstance();
        boolean f3 = mc.getDebugOverlay().showDebugScreen();
        boolean live = ring != null && !ctlFailed;
        if (live) {
            long now = System.nanoTime();
            if (now - hudNextNs >= 0) {
                hudNextNs = now + HUD_PERIOD_NS;
                refreshSimple(mc);
                if (f3 || hudDetailed) refreshDetailed(mc);
            }
        }
        // F3 açıkken ayrıntılar F3'ün sol sütununa eklenir (DebugScreenOverlayMixin); üst üste binmesin.
        if (f3 && !mc.options.hideGui) return;  // F1 açıkken F3 ekranı çizilmez: sade satır görünür kalır
        // 1.21.6+: renk ARGB olmalı, alfa 0 olursa metin görünmez. Motor yüklenemediyse hata metni yine görünür.
        // v3.3: FPS Sayacı kapalıysa sade satır çizilmez (Ultra Benchmark'ta sayaç her zaman görünür).
        int x = com.hybridengine.hud.ExtraHud.mainX(g.guiWidth()), y0 = com.hybridengine.hud.ExtraHud.mainY(g.guiHeight());
        int y = y0;
        hudX = x;
        if (hudFpsOn || !live || RenderScale.skyOnly) {
            g.drawString(mc.font, hudText, x, y0, 0xFF55FF55, true);
            y = y0 + 10;
        }
        if (hudBackendOn && com.hybridengine.core.FeatureGate.ready()) {  // metin bir kez kurulur, karede tahsis yok
            g.drawString(mc.font, com.hybridengine.core.FeatureGate.hudLine(), x, y, 0xFFAAAAAA, true);
            y += 10;
        }
        if (live && hudDetailed) {
            g.drawString(mc.font, hudStats, x, y, 0xFF55FF55, true);
            g.drawString(mc.font, hudLine2, x, y + 10, 0xFF55FF55, true);
            g.drawString(mc.font, hudBase, x, y + 20, 0xFFAAAAAA, true);
            y += 30;
            if (FrameGen.enabled || PresentCap.active()) {
                g.drawString(mc.font, hudLine3, x, y, 0xFF55FFFF, true);
                y += 10;
            }
        }
        hudNextY = y;
    }

    /** F3 sol sütununa ayrıntılı satırlar (4 Hz'de kurulmuş hazır String'ler; burada tahsis yok). */
    public static void appendDebugLines(List<String> out) {
        if (ring == null || ctlFailed || hudStats.isEmpty()) return;
        out.add("");
        out.add("[HybridEngine]");
        out.add(hudStats);
        out.add(hudLine2);
        out.add(hudBase);
        if (com.hybridengine.core.FeatureGate.ready()) out.add(com.hybridengine.core.FeatureGate.hudLine());
        out.add(com.hybridengine.core.PipelineInfo.hudLine());  // v7.1 hat, elenen %, VRAM
        out.add(com.hybridengine.vkt.VktTerrain.captureLine());
        if (!com.hybridengine.core.PipelineInfo.bottleneck.isEmpty()) out.add("Darbogaz: " + com.hybridengine.core.PipelineInfo.bottleneck);
        if (!com.hybridengine.core.PipelineInfo.health.isEmpty()) out.add("Donanim: " + com.hybridengine.core.PipelineInfo.health);
        if (FrameGen.enabled || PresentCap.active()) out.add(hudLine3);
        if (!GpuProfile.summary.isEmpty()) out.add(GpuProfile.summary);
        out.add(RenderScale.disableStars ? SKY_OFF : SKY_ON);
        out.add(RenderScale.skyOnly ? ULTRA_ON : ULTRA_OFF);
    }

    private static final String ULTRA_ON = "Ultra Benchmark: aktif (dünya çizilmiyor, varlık/parçacık/sunucu tick'i duruk;"
            + " ekrana gitmeyen karelerde dünya hazırlığı (kamera, ışık, sis, gökyüzü), GUI ve hedef temizlikleri atlanır;"
            + " bu kareler GPU'ya çizim göndermeyen boş karelerdir, FPS döngü FPS'idir)";
    private static final String ULTRA_OFF = "Ultra Benchmark: kapalı";

    private static final String SKY_OFF = "Gökyüzü: yıldızlar kapalı (sky.disableStars)";
    private static final String SKY_ON = "Gökyüzü: yıldızlar açık";

    /** SelfTest: sade HUD satırı ve F3 satırlarını şimdi kurar (render thread'i). */
    static String hudSnapshot() {
        if (ring == null || ctlFailed) return "HUD motoru yok";
        Minecraft mc = Minecraft.getInstance();
        refreshSimple(mc);
        refreshDetailed(mc);
        List<String> f3 = new java.util.ArrayList<>();
        appendDebugLines(f3);
        f3.removeIf(s -> s.isEmpty() || s.startsWith("["));
        return hudText + " || F3: " + String.join(" / ", f3);
    }
}
