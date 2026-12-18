package com.photonpulse.bench;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.LocalDateTime;
import java.time.ZoneOffset;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.stream.Stream;

import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.fabric.api.client.command.v2.ClientCommandManager;
import net.fabricmc.fabric.api.client.command.v2.ClientCommandRegistrationCallback;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.loader.api.FabricLoader;
import net.minecraft.SharedConstants;
import net.minecraft.client.Minecraft;
import net.minecraft.client.Options;
import net.minecraft.client.gui.screens.TitleScreen;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.network.chat.Component;
import net.minecraft.world.Difficulty;
import net.minecraft.world.flag.FeatureFlags;
import net.minecraft.world.level.GameRules;
import net.minecraft.world.level.GameType;
import net.minecraft.world.level.LevelSettings;
import net.minecraft.world.level.WorldDataConfiguration;
import net.minecraft.world.level.levelgen.WorldOptions;
import net.minecraft.world.level.levelgen.presets.WorldPresets;

import org.lwjgl.opengl.GL11;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * PPL Bench: sabit sahne FPS ölçümü. Hiçbir şey yapmaz, ta ki -Dpplbench.auto=true (dünyayı kur, ölç, yaz, oyunu
 * kapat; FPS kapısı ve telefon testi bunu kullanır) ya da sohbette /pplbench (ölç, başlık ekranına dön) gelene kadar.
 *
 * Akış: "pplbench" dünyası silinir, Scene.SEED ile yeniden kurulur; seyirci modu, öğlen, açık hava, mob doğumu kapalı.
 * Başlangıç duruşunda bekleme (chunk üretimi/derlemesi durulsun) + ısınma, sonra Scene yolunda 60 s kare kaydı.
 * Çıktı: <oyun klasörü>/pplbench/<zaman>.json + .csv ve latest.json.
 */
public final class PplBench implements ClientModInitializer {
    private static final Logger LOG = LoggerFactory.getLogger("pplbench");
    public static final boolean AUTO = Boolean.getBoolean("pplbench.auto");
    private static final double SETTLE_S = Double.parseDouble(System.getProperty("pplbench.settle", "20"));
    private static final double WARMUP_S = Double.parseDouble(System.getProperty("pplbench.warmup", "10"));
    private static final double TIMEOUT_S = Double.parseDouble(System.getProperty("pplbench.timeout", "480"));
    /** true: oyuncunun görüş/FPS ayarlarına dokunulmaz (diğer launcher'larla kıyas için). */
    private static final boolean KEEP_SETTINGS = Boolean.getBoolean("pplbench.keepSettings");
    private static final String LABEL = System.getProperty("pplbench.label", "");

    private enum St { IDLE, LEAVE, CREATE, JOIN, SETTLE, RUN, DONE }

    private static St st = St.IDLE;
    private static long startNs, phaseNs, lastNs, runStartNs;
    private static double[] ms;
    private static byte[] seg;
    private static int n;
    private static String glRenderer = "", glVendor = "", glVersion = "";
    private static boolean commandsSent, quitQueued;
    private static Object[] saved;

    @Override
    public void onInitializeClient() {
        ClientCommandRegistrationCallback.EVENT.register((d, ctx) -> d.register(ClientCommandManager.literal("pplbench").executes(c -> {
            if (st == St.IDLE) {
                st = St.LEAVE;
                startNs = System.nanoTime();
                c.getSource().sendFeedback(Component.literal("PPL Bench: dünya \"" + Scene.WORLD + "\" kuruluyor, "
                        + (int) (SETTLE_S + WARMUP_S + Scene.totalSeconds()) + " s sürer. Dokunmayın."));
            }
            return 1;
        })));
        ClientTickEvents.END_CLIENT_TICK.register(PplBench::tick);
        if (AUTO) LOG.info("PPL Bench: otomatik mod, ana menüde başlayacak");
    }

    /** İstemci tick sonu: dünya kurulumu ve komutlar (çizim dışında). */
    private static void tick(Minecraft mc) {
        if (st == St.IDLE) {
            if (AUTO && !quitQueued && mc.screen instanceof TitleScreen && mc.level == null && mc.getOverlay() == null) {
                st = St.CREATE;
                startNs = System.nanoTime();
            }
            return;
        }
        if (st != St.DONE && (System.nanoTime() - startNs) / 1e9 > TIMEOUT_S) {
            finish(mc, "zaman asimi: " + st + " asamasinda " + (int) TIMEOUT_S + " s doldu");
            return;
        }
        switch (st) {
            case LEAVE -> {
                if (mc.level != null) {
                    mc.level.disconnect(ClientLevel.DEFAULT_QUIT_MESSAGE);
                    mc.disconnectWithSavingScreen();
                    return;
                }
                if (mc.getSingleplayerServer() == null) st = St.CREATE;
            }
            case CREATE -> create(mc);
            case JOIN -> {
                LocalPlayer p = mc.player;
                if (p == null || mc.level == null || mc.getOverlay() != null) return;
                if (!commandsSent) {
                    applySettings(mc);
                    p.connection.sendCommand("gamemode spectator");
                    p.connection.sendCommand("time set 6000");
                    p.connection.sendCommand("weather clear 1000000");
                    commandsSent = true;
                }
                if (mc.screen != null) mc.setScreen(null);
                phaseNs = System.nanoTime();
                st = St.SETTLE;
                LOG.info("PPL Bench: dünyaya girildi, {} s bekleme + {} s ısınma", SETTLE_S, WARMUP_S);
            }
            default -> {}
        }
    }

    private static void create(Minecraft mc) {
        Path dir = mc.gameDirectory.toPath().resolve("saves").resolve(Scene.WORLD);
        try {
            if (Files.exists(dir)) {
                try (Stream<Path> w = Files.walk(dir)) {
                    for (Path f : w.sorted(Comparator.reverseOrder()).toList()) Files.delete(f);
                }
            }
        } catch (IOException e) {
            finish(mc, "eski dunya silinemedi: " + e);
            return;
        }
        GameRules rules = new GameRules(FeatureFlags.DEFAULT_FLAGS);
        rules.getRule(GameRules.RULE_DAYLIGHT).set(false, null);
        rules.getRule(GameRules.RULE_WEATHER_CYCLE).set(false, null);
        rules.getRule(GameRules.RULE_DOMOBSPAWNING).set(false, null);
        LevelSettings ls = new LevelSettings(Scene.WORLD, GameType.CREATIVE, false, Difficulty.PEACEFUL, true, rules,
                WorldDataConfiguration.DEFAULT);
        commandsSent = false;
        st = St.JOIN;
        LOG.info("PPL Bench: dünya kuruluyor (seed {})", Scene.SEED);
        mc.createWorldOpenFlows().createFreshLevel(Scene.WORLD, ls, new WorldOptions(Scene.SEED, true, false),
                WorldPresets::createNormalWorldDimensions, new TitleScreen());
    }

    private static void applySettings(Minecraft mc) {
        Options o = mc.options;
        o.pauseOnLostFocus = false;
        if (KEEP_SETTINGS) return;
        saved = new Object[] {o.renderDistance().get(), o.simulationDistance().get(), o.enableVsync().get(),
                o.framerateLimit().get(), o.fov().get()};
        o.renderDistance().set(12);
        o.simulationDistance().set(8);
        o.enableVsync().set(false);
        o.framerateLimit().set(260);  // 260 = sınırsız
        o.fov().set(70);
    }

    private static void restoreSettings(Minecraft mc) {
        if (saved == null) return;
        Options o = mc.options;
        o.renderDistance().set((Integer) saved[0]);
        o.simulationDistance().set((Integer) saved[1]);
        o.enableVsync().set((Boolean) saved[2]);
        o.framerateLimit().set((Integer) saved[3]);
        o.fov().set((Integer) saved[4]);
        o.save();
        saved = null;
    }

    /** Her gerçek karenin başı (MinecraftFrameMixin). */
    public static void frame() {
        if (st != St.SETTLE && st != St.RUN) return;
        Minecraft mc = Minecraft.getInstance();
        LocalPlayer p = mc.player;
        if (p == null || mc.level == null) return;
        if (mc.screen != null) mc.setScreen(null);
        mc.getFramerateLimitTracker().onInputReceived();  // girdisiz test: vanilla AFK sınırı (30/10 FPS) devreye girmesin
        long now = System.nanoTime();
        if (st == St.SETTLE) {
            pose(p, -1);
            if (glRenderer.isEmpty()) {
                glRenderer = String.valueOf(GL11.glGetString(GL11.GL_RENDERER));
                glVendor = String.valueOf(GL11.glGetString(GL11.GL_VENDOR));
                glVersion = String.valueOf(GL11.glGetString(GL11.GL_VERSION));
            }
            if ((now - phaseNs) / 1e9 < SETTLE_S + WARMUP_S) return;
            ms = new double[400_000];
            seg = new byte[ms.length];
            n = 0;
            runStartNs = lastNs = now;
            st = St.RUN;
            LOG.info("PPL Bench: ölçüm başladı ({} s)", Scene.totalSeconds());
            return;
        }
        double t = (now - runStartNs) / 1e9;
        if (n < ms.length) {
            ms[n] = (now - lastNs) / 1e6;
            seg[n] = (byte) Math.min(Scene.segment(t - (now - lastNs) / 1e9), Scene.NAMES.length - 1);  // karenin başladığı bölüm
            n++;
        }
        lastNs = now;
        if (t >= Scene.totalSeconds()) {
            finish(mc, null);
            return;
        }
        pose(p, t);
    }

    private static void pose(LocalPlayer p, double t) {
        double[] q = Scene.pose(t);
        p.setDeltaMovement(0, 0, 0);
        p.snapTo(q[0], q[1], q[2], (float) q[3], (float) q[4]);
        p.setYHeadRot((float) q[3]);
    }

    private static void finish(Minecraft mc, String error) {
        st = St.DONE;
        String file = null;
        Stats total = Stats.of(ms == null ? new double[0] : ms, n);
        try {
            file = write(mc, error);
        } catch (Throwable e) {
            LOG.error("PPL Bench: sonuç yazılamadı", e);
        }
        if (error != null) LOG.error("PPL Bench HATA: {}", error);
        LOG.info("PPL Bench SONUC: ort {} FPS, %1 düşük {} FPS, {} kare -> {}", Report.num(total.avgFps),
                Report.num(total.low1Fps), total.frames, file);
        restoreSettings(mc);
        if (mc.player != null && error == null) {
            mc.gui.getChat().addMessage(Component.literal("PPL Bench: ort " + Math.round(total.avgFps) + " FPS, %1 düşük "
                    + Math.round(total.low1Fps) + " FPS. Kayıt: pplbench/latest.json"));
        }
        ms = null;
        seg = null;
        if (AUTO) {
            quit(mc);
        } else {
            st = St.IDLE;
        }
    }

    /** Kaydet ve çık: önce dünyadan çıkılır (entegre sunucu kaydedip durur), sonra oyun kapanır. */
    private static void quit(Minecraft mc) {
        quitQueued = true;
        boolean[] done = {false};
        ClientTickEvents.END_CLIENT_TICK.register(m -> {
            if (done[0]) return;
            done[0] = true;
            if (m.level != null) {
                m.level.disconnect(ClientLevel.DEFAULT_QUIT_MESSAGE);
                m.disconnectWithSavingScreen();
            }
            m.stop();
        });
    }

    private static String write(Minecraft mc, String error) throws IOException {
        Path out = mc.gameDirectory.toPath().resolve("pplbench");
        Files.createDirectories(out);
        String stamp = LocalDateTime.now(ZoneOffset.UTC).format(DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss"));
        Stats[] segs = new Stats[Scene.NAMES.length];
        StringBuilder csv = new StringBuilder(n * 16 + 32).append("frame,segment,ms\n");
        for (int s = 0; s < segs.length; s++) {
            double[] part = new double[n];
            int k = 0;
            for (int i = 0; i < n; i++) if (seg[i] == s) part[k++] = ms[i];
            segs[s] = Stats.of(part, k);
        }
        for (int i = 0; i < n; i++) csv.append(i).append(',').append(Scene.NAMES[seg[i]]).append(',').append(Report.num(ms[i])).append('\n');

        Map<String, String> info = new LinkedHashMap<>();
        info.put("time", LocalDateTime.now(ZoneOffset.UTC).toString() + "Z");
        info.put("label", LABEL);
        info.put("mc", SharedConstants.getCurrentVersion().name());
        info.put("glRenderer", glRenderer);
        info.put("glVendor", glVendor);
        info.put("glVersion", glVersion);
        info.put("os", System.getProperty("os.name") + " " + System.getProperty("os.version") + " " + System.getProperty("os.arch"));
        info.put("java", System.getProperty("java.vendor") + " " + System.getProperty("java.version"));
        info.put("cpuThreads", Integer.toString(Runtime.getRuntime().availableProcessors()));
        info.put("maxHeapMb", Long.toString(Runtime.getRuntime().maxMemory() >> 20));
        info.put("window", mc.getWindow().getWidth() + "x" + mc.getWindow().getHeight());
        info.put("hybridengine", FabricLoader.getInstance().getModContainer("hybridengine")
                .map(m -> m.getMetadata().getVersion().getFriendlyString()).orElse(""));
        Map<String, String> settings = new LinkedHashMap<>();
        Options o = mc.options;
        settings.put("forced", Boolean.toString(!KEEP_SETTINGS));
        settings.put("renderDistance", String.valueOf(o.renderDistance().get()));
        settings.put("simulationDistance", String.valueOf(o.simulationDistance().get()));
        settings.put("vsync", String.valueOf(o.enableVsync().get()));
        settings.put("maxFps", String.valueOf(o.framerateLimit().get()));
        settings.put("fov", String.valueOf(o.fov().get()));
        settings.put("graphics", String.valueOf(o.graphicsMode().get()));
        settings.put("settleSeconds", Report.num(SETTLE_S));
        settings.put("warmupSeconds", Report.num(WARMUP_S));
        List<String[]> mods = new ArrayList<>();
        FabricLoader.getInstance().getAllMods().stream()
                .map(m -> new String[] {m.getMetadata().getId(), m.getMetadata().getVersion().getFriendlyString()})
                .filter(m -> !m[0].startsWith("fabric-") && !m[0].equals("java") && !m[0].equals("mixinextras"))
                .sorted(Comparator.comparing(m -> m[0]))
                .forEach(mods::add);

        String json = Report.json(info, settings, mods, Scene.NAMES, Scene.SECONDS, segs,
                Stats.of(ms == null ? new double[0] : ms, n), error);
        Path j = out.resolve(stamp + ".json");
        Files.writeString(j, json, StandardCharsets.UTF_8);
        Files.writeString(out.resolve(stamp + ".csv"), csv, StandardCharsets.UTF_8);
        Files.writeString(out.resolve("latest.json"), json, StandardCharsets.UTF_8);
        return j.toString();
    }
}
