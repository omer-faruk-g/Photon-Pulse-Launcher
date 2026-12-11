package com.hybridengine;

import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

import com.mojang.blaze3d.platform.NativeImage;

import net.minecraft.client.Minecraft;
import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.client.renderer.texture.DynamicTexture;
import net.minecraft.client.resources.PlayerSkin;
import net.minecraft.resources.ResourceLocation;

/**
 * HybridLauncher'da çizilen skin'i yerel oyuncuya uygular: {@code <gameDir>/hybridengine/skin.png} (64x64) +
 * {@code skin_model.txt} (slim/classic). v3.5: {@code cape.png} (64x32, PPL pelerini) varsa pelerin de uygulanır.
 * Yalnızca bu istemcide görünür; sunucuya/diğer oyunculara gönderilmez (sunucuda görünürlük: SkinsRestorerBridge).
 * Dosya her 2 sn'de bir (tick'te, değişiklik zamanıyla) kontrol edilir; değişince doku yeniden yüklenir.
 * Render yolunda tahsis yok: getSkin her karede önbellekteki aynı PlayerSkin nesnesini döner.
 */
public final class SkinOverride {
    private SkinOverride() {}

    private static final ResourceLocation LOC = ResourceLocation.fromNamespaceAndPath("hybridengine", "skin/local");
    private static final ResourceLocation CAPE = ResourceLocation.fromNamespaceAndPath("hybridengine", "cape/local");
    private static final int CHECK_TICKS = 40;

    private static File png, modelFile, capeFile;
    private static long loadedStamp = Long.MIN_VALUE, capeStamp = Long.MIN_VALUE;
    private static boolean active, slim, capeActive;
    private static PlayerSkin lastOriginal, cached;

    static void init(Path dir) {
        png = dir.resolve("skin.png").toFile();
        modelFile = dir.resolve("skin_model.txt").toFile();
        capeFile = dir.resolve("cape.png").toFile();
        SkinsRestorerBridge.init(dir);
        PplSkinSync.init(dir);
    }

    /** İstemci tick'i (Render thread'i): dosya değiştiyse dokuyu yeniden yükler. */
    static void tick(int tick) {
        if (png == null) return;
        SkinsRestorerBridge.tick(Minecraft.getInstance());
        PplSkinSync.tick(Minecraft.getInstance());
        if (tick % CHECK_TICKS != 0) return;
        tickCape();
        long stamp = png.lastModified() ^ (modelFile.lastModified() * 31);  // dosya yoksa 0
        if (stamp == loadedStamp) return;
        loadedStamp = stamp;
        if (!png.isFile()) {
            if (active) HybridEngineClient.LOG.info("Ozel skin kaldirildi, varsayilan skin kullaniliyor");
            active = false;
            cached = lastOriginal = null;
            return;
        }
        try (InputStream in = new FileInputStream(png)) {
            NativeImage img = NativeImage.read(in);
            if (img.getWidth() != 64 || img.getHeight() != 64) {
                HybridEngineClient.LOG.warn("skin.png 64x64 olmali ({}x{}), yok sayildi", img.getWidth(), img.getHeight());
                img.close();
                active = false;
                return;
            }
            // Vanilla ile aynı: taban katman bölgeleri opak (silgiyle açılan delikler görünmesin).
            noAlpha(img, 0, 0, 32, 16);
            noAlpha(img, 0, 16, 64, 32);
            noAlpha(img, 16, 48, 48, 64);
            Minecraft.getInstance().getTextureManager().register(LOC, new DynamicTexture(() -> "hybridengine skin", img));
            slim = modelFile.isFile()
                    && Files.readString(modelFile.toPath(), StandardCharsets.UTF_8).trim().equalsIgnoreCase("slim");
            cached = lastOriginal = null;  // model/doku değişti: PlayerSkin yeniden kurulsun
            active = true;
            HybridEngineClient.LOG.info("Ozel skin yuklendi ({}): {}", slim ? "slim" : "classic", png);
        } catch (Exception e) {
            active = false;
            HybridEngineClient.LOG.warn("skin.png okunamadi: {}", e.toString());
        }
    }

    /** cape.png (64x32 ya da 64x64, vanilla pelerin yerleşimi) değiştiyse yeniden yükler. */
    private static void tickCape() {
        long stamp = capeFile.lastModified();  // dosya yoksa 0
        if (stamp == capeStamp) return;
        capeStamp = stamp;
        cached = lastOriginal = null;
        if (!capeFile.isFile()) {
            capeActive = false;
            return;
        }
        try (InputStream in = new FileInputStream(capeFile)) {
            NativeImage img = NativeImage.read(in);
            if (img.getWidth() != 64 || (img.getHeight() != 32 && img.getHeight() != 64)) {
                HybridEngineClient.LOG.warn("cape.png 64x32 olmali ({}x{}), yok sayildi", img.getWidth(), img.getHeight());
                img.close();
                capeActive = false;
                return;
            }
            Minecraft.getInstance().getTextureManager().register(CAPE, new DynamicTexture(() -> "hybridengine cape", img));
            capeActive = true;
            HybridEngineClient.LOG.info("PPL pelerini yuklendi: {}", capeFile);
        } catch (Exception e) {
            capeActive = false;
            HybridEngineClient.LOG.warn("cape.png okunamadi: {}", e.toString());
        }
    }

    private static void noAlpha(NativeImage img, int x0, int y0, int x1, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) img.setPixel(x, y, img.getPixel(x, y) | 0xFF000000);
    }

    /** AbstractClientPlayer.getSkin dönüşü: yerel oyuncuysa bizim skin'imiz (pelerin/elytra korunur). */
    public static PlayerSkin apply(AbstractClientPlayer p, PlayerSkin original) {
        if (original == null) return null;
        if (!p.getUUID().equals(Minecraft.getInstance().getUser().getProfileId())) return PplSkinSync.apply(p, original);
        if (!active && !capeActive) return original;
        if (cached == null || (original != lastOriginal && !original.equals(lastOriginal))) {
            lastOriginal = original;
            cached = new PlayerSkin(active ? LOC : original.texture(), active ? null : original.textureUrl(),
                    capeActive ? CAPE : original.capeTexture(), capeActive ? CAPE : original.elytraTexture(),
                    active ? (slim ? PlayerSkin.Model.SLIM : PlayerSkin.Model.WIDE) : original.model(), true);
        }
        return cached;
    }
}
