package com.hybridengine.render;

import java.io.Reader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Properties;

import com.hybridengine.AtomicProps;
import com.hybridengine.HybridEngineClient;
import com.hybridengine.HybridFlags;
import com.hybridengine.pack.ModpackLock;
import com.mojang.blaze3d.opengl.GlTexture;

import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.keybinding.v1.KeyBindingHelper;
import net.fabricmc.loader.api.FabricLoader;
import net.minecraft.client.KeyMapping;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.components.toasts.SystemToast;
import net.minecraft.client.renderer.texture.AbstractTexture;
import net.minecraft.client.renderer.texture.TextureAtlas;
import net.minecraft.network.chat.Component;

import org.lwjgl.glfw.GLFW;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL13;
import org.lwjgl.opengl.GL14;

/**
 * 6.4 ayarları ve kısayollar. {@code <gameDir>/hybridengine/render.properties} (kilit dışı; launcher'ın Performans
 * sekmesi de yazar): render.scale 5..100 (tam sayı %), render.cas, render.casSharpness 0..1, render.lodBias 0..4|auto,
 * sky.disableStars true|false, benchmark.skyOnly true|false (varsayılan false).
 * F6 ölçek döngüsü (100 > 75 > 66 > 50 hazır basamakları; özel değerden bir alttaki basamağa), F7 CAS (F8 6.2 kare üretiminde). LOD bias blok atlasına doku parametresi olarak verilir
 * (Sodium 0.7.3 sampler nesnesi kullanmıyor); "auto" baskı 0-3'ü izler. Dosya yalnızca tuşla yazılır (kare yolunda değil).
 */
public final class RenderScale implements ClientModInitializer {
    private static final int[] SCALES = {100, 75, 66, 50};  // yalnızca F6 döngüsü; dosyada 5..100 serbest
    public static final int MIN_SCALE = 5, MAX_SCALE = 100;
    public static final float MAX_BIAS = 4f;
    private static final float[] AUTO_BIAS = {0f, 0.25f, 0.5f, 1f};  // baskı 0..3

    public static int percent = 100;
    public static boolean cas = true;
    /** 7.5 render.upscale=temporal: ölçek < %100'de TAAU (TemporalUpscale); false = uzamsal (CAS ya da bilinear). */
    public static boolean temporal = false;
    public static float sharpness = 0.6f;
    /** sky.disableStars (varsayılan açık): SkyRendererMixin gece yıldız çizimini atlar. Sayaçlar render thread'inde. */
    public static boolean disableStars = true;
    public static long starsSkipped, starsDrawn;
    /**
     * benchmark.skyOnly (varsayılan kapalı): yalnızca tavan FPS ölçümü için. LevelRendererMixin ana geçişi (teren,
     * entity, block entity, blok çerçevesi), parçacık/bulut/hava/geç debug geçişlerini; GameRendererMixin eldeki
     * eşyayı atlar. Gökyüzü ve arayüz çizilir. Sayaç render thread'inde (atlanan ana geçiş). v1.2.6: kamera sabitken
     * Sodium görünürlük taraması, istemci entity/parçacık tick'i ve yerleşik sunucu tick'i de durur (SkyOnlyLoad).
     */
    public static boolean skyOnly = false;
    /** Dosyadaki değer. skyOnly çalışma anı durumudur: kapanışta sıfırlanır (SkyOnlyLoad), menüde buradan kurulur. */
    public static boolean skyOnlyCfg = false;
    public static long worldSkipped;
    private static float bias;          // sabit bias
    private static boolean autoBias;
    private static String biasKey = "0";

    private static float appliedBias;
    private static int appliedTex;
    private static boolean toastShown;
    private static long nextLogNs;
    private static Path file;

    @Override
    public void onInitializeClient() {
        file = FabricLoader.getInstance().getGameDir().resolve("hybridengine").resolve("render.properties");
        load();
        KeyMapping scaleKey = KeyBindingHelper.registerKeyBinding(
                new KeyMapping("key.hybridengine.renderscale", GLFW.GLFW_KEY_F6, "key.categories.hybridengine"));
        KeyMapping casKey = KeyBindingHelper.registerKeyBinding(
                new KeyMapping("key.hybridengine.cas", GLFW.GLFW_KEY_F7, "key.categories.hybridengine"));
        ClientTickEvents.END_CLIENT_TICK.register(mc -> {
            boolean changed = false;
            while (scaleKey.consumeClick()) {
                percent = nextPreset(percent);
                changed = true;
            }
            while (casKey.consumeClick()) {  // 7.5: CAS -> Temporal (+CAS) -> Bilinear -> CAS
                if (!temporal && cas) temporal = true;
                else if (temporal) {
                    temporal = false;
                    cas = false;
                } else cas = true;
                TemporalUpscale.invalidate();
                changed = true;
            }
            if (changed) {
                save();
                if (mc.player != null) mc.gui.setOverlayMessage(Component.literal(statusLine()), false);
            }
            applyLodBias(mc);
            SkyOnlyLoad.sync(mc);
            if (!toastShown && ModpackLock.needsRestart() && mc.screen != null) {
                toastShown = true;
                SystemToast.addOrUpdate(mc.getToastManager(), SystemToast.SystemToastId.PERIODIC_NOTIFICATION,
                        Component.literal("Modpack onarildi"), Component.literal("Degisiklik icin oyunu yeniden baslat"));
            }
            long now = System.nanoTime();
            if (now >= nextLogNs) {
                nextLogNs = now + 10_000_000_000L;
                if (DynamicRes.enabled && mc.level != null) HybridEngineClient.LOG.info("7.8 dinamik cozunurluk {}", DynamicRes.status());
                if (percent < 100 && mc.level != null && WorldTarget.srcW > 0) {
                    HybridEngineClient.LOG.info("6.4 | olcek %{} ({}x{} -> {}x{}) | CAS {} {} | temporal {} | CAS GPU {} ms | LOD bias {}",
                            percent, WorldTarget.srcW, WorldTarget.srcH, WorldTarget.dstW, WorldTarget.dstH,
                            cas ? "acik" : "kapali", sharpness, temporal ? TemporalUpscale.status() : "kapali", String.format("%.3f", WorldTarget.casGpuMs), appliedBias);
                }
            }
        });
        HybridEngineClient.LOG.info("6.4 ayarlari | olcek %{} | CAS {} {} | LOD bias {} | yildizlar {} | ultra benchmark {}"
                + " | modpack {}", percent, cas, sharpness, biasKey, disableStars ? "kapali" : "acik",
                skyOnly ? "AKTIF (dunya cizilmez)" : "kapali", ModpackLock.status());
    }

    /** 7.8: bu karede kullanılan ölçek (dinamik çözünürlük açıksa elle seçilenin altına inebilir). */
    public static int effective() {
        return DynamicRes.effective(percent);
    }

    /** Action bar satırı: "Ölçek %75 | CAS açık | LOD +0.5 | Modpack: kilitli 34/34". */
    public static String statusLine() {
        String b = autoBias ? "oto " + appliedBias : (bias == 0 ? "0" : "+" + bias);
        String up = temporal ? "Temporal" + (cas ? " + CAS" : "") : cas ? "CAS" : "Bilinear";
        return "Ölçek %" + percent + (DynamicRes.enabled ? " (dinamik: %" + effective() + ")" : "") + (WorldTarget.unavailable() ? " (kullanılamıyor)" : "") + " | Büyütme " + up
                + " | LOD " + b + " | Modpack: " + ModpackLock.status();
    }

    // Blok atlası doku nesnesine GL_TEXTURE_LOD_BIAS: yalnızca değer ya da doku (kaynak paketi yeniden yükleme)
    // değişince. Vanilla eşya/düşen blok da aynı atlası kullandığından onlar da etkilenir.
    private static void applyLodBias(Minecraft mc) {
        // Atlas ilk kaynak yüklemesinden sonra oluşur; dünya yokken (yükleme/menü) dokunulmaz.
        if (mc.level == null) return;
        float want = (autoBias ? AUTO_BIAS[Math.max(0, Math.min(3, HybridFlags.pressure))] : bias) + TemporalUpscale.mipBias();
        AbstractTexture t = mc.getTextureManager().getTexture(TextureAtlas.LOCATION_BLOCKS);
        if (!(t.getTexture() instanceof GlTexture g)) return;
        if (g.glId() == appliedTex && want == appliedBias) return;
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        int prev = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, g.glId());
        GL11.glTexParameterf(GL11.GL_TEXTURE_2D, GL14.GL_TEXTURE_LOD_BIAS, want);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, prev);
        GL13.glActiveTexture(prevActive);
        appliedTex = g.glId();
        appliedBias = want;
    }

    /** F6: mevcut değerin altındaki ilk hazır basamak; en alttan (ya da altından) %100'e döner. */
    private static int nextPreset(int p) {
        for (int s : SCALES)
            if (s < p) return s;
        return SCALES[0];
    }

    private static void load() {
        Properties p = new Properties();
        if (Files.isRegularFile(file)) {
            try (Reader r = Files.newBufferedReader(file)) {
                p.load(r);
            } catch (Exception e) {
                HybridEngineClient.LOG.warn("render.properties okunamadi: {}", e.toString());
            }
        }
        try {
            int s = Integer.parseInt(p.getProperty("render.scale", "100").trim());
            percent = Math.max(MIN_SCALE, Math.min(MAX_SCALE, s));
        } catch (NumberFormatException e) {
            percent = 100;
        }
        cas = !"false".equalsIgnoreCase(p.getProperty("render.cas", "true").trim());
        temporal = "temporal".equalsIgnoreCase(p.getProperty("render.upscale", "cas").trim());
        try {
            sharpness = Math.max(0f, Math.min(1f, Float.parseFloat(p.getProperty("render.casSharpness", "0.6").trim())));
        } catch (NumberFormatException e) {
            sharpness = 0.6f;
        }
        setLodBias(p.getProperty("render.lodBias", "0"));
        DynamicRes.enabled = "true".equalsIgnoreCase(p.getProperty("render.dynamic", "false").trim());
        try {
            DynamicRes.min = Math.max(MIN_SCALE, Math.min(MAX_SCALE, Integer.parseInt(p.getProperty("render.dynamicMin", "50").trim())));
        } catch (NumberFormatException e) {
            DynamicRes.min = 50;
        }
        String tgt = p.getProperty("render.dynamicTarget", "auto").trim();
        try {
            DynamicRes.targetFps = "auto".equalsIgnoreCase(tgt) ? 0 : Math.max(0, Math.min(1000, Integer.parseInt(tgt)));
        } catch (NumberFormatException e) {
            DynamicRes.targetFps = 0;
        }
        disableStars = !"false".equalsIgnoreCase(p.getProperty("sky.disableStars", "true").trim());
        skyOnlyCfg = skyOnly = "true".equalsIgnoreCase(p.getProperty("benchmark.skyOnly", "false").trim());
        if (!Files.isRegularFile(file)) save();
    }

    /** "0".."4" ya da "auto"; dosyaya yazmaz (SelfTest de kullanır). Sonraki tikte atlasa uygulanır. */
    public static void setLodBias(String key) {
        biasKey = key.trim();
        autoBias = "auto".equalsIgnoreCase(biasKey);
        try {
            bias = autoBias ? 0f : Math.max(0f, Math.min(MAX_BIAS, Float.parseFloat(biasKey)));
        } catch (NumberFormatException e) {
            bias = 0f;
        }
    }

    /** SelfTest: uygulanan bias ve atlasın şu anki doku nesnesine uygulanıp uygulanmadığı. */
    public static String lodState(Minecraft mc) {
        AbstractTexture t = mc.getTextureManager().getTexture(TextureAtlas.LOCATION_BLOCKS);
        int cur = t.getTexture() instanceof GlTexture g ? g.glId() : -1;
        float real = 0f;
        if (cur > 0) {
            int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
            GL13.glActiveTexture(GL13.GL_TEXTURE0);
            int prev = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, cur);
            real = GL11.glGetTexParameterf(GL11.GL_TEXTURE_2D, GL14.GL_TEXTURE_LOD_BIAS);
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, prev);
            GL13.glActiveTexture(prevActive);
        }
        return "anahtar " + biasKey + " | uygulanan " + appliedBias + " | atlas dokusu " + real + " | doku " + cur
                + (cur == appliedTex ? " (guncel)" : " (ESKI: " + appliedTex + ")");
    }

    private static void save() {
        Properties p = new Properties();
        p.setProperty("render.scale", Integer.toString(percent));
        p.setProperty("render.cas", Boolean.toString(cas));
        p.setProperty("render.upscale", temporal ? "temporal" : "cas");
        p.setProperty("render.casSharpness", Float.toString(sharpness));
        p.setProperty("render.lodBias", biasKey);
        p.setProperty("render.dynamic", Boolean.toString(DynamicRes.enabled));
        p.setProperty("render.dynamicMin", Integer.toString(DynamicRes.min));
        p.setProperty("render.dynamicTarget", DynamicRes.targetFps > 0 ? Integer.toString(DynamicRes.targetFps) : "auto");
        p.setProperty("sky.disableStars", Boolean.toString(disableStars));
        p.setProperty("benchmark.skyOnly", Boolean.toString(skyOnlyCfg));
        try {
            AtomicProps.store(file, p, "HybridEngine 6.4 | render.scale: 5..100 (dunya; GUI hep %100) | render.cas: true/false"
                    + " | render.casSharpness: 0..1 | render.upscale: cas/temporal (7.5 TAAU, olcek < 100) | render.lodBias: 0..4/auto (auto: baski 0-3) | sky.disableStars: true/false"
                    + " | benchmark.skyOnly: true/false (yalnizca tavan FPS testi; dunya cizilmez)"
                    + " | render.dynamic: true/false (7.8 dinamik cozunurluk: olcek render.dynamicMin ile render.scale arasinda kare suresine gore)"
                    + " | render.dynamicTarget: auto (FPS siniri ya da ekran Hz) veya FPS");
        } catch (Exception e) {
            HybridEngineClient.LOG.warn("render.properties yazilamadi: {}", e.toString());
        }
    }
}
