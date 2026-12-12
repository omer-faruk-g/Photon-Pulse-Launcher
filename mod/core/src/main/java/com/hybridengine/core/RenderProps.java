package com.hybridengine.core;

import java.io.Reader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Properties;

/**
 * hybridengine/render.properties'in render ölçeği alanları (salt okunur): render.scale 5..100, render.cas,
 * render.casSharpness 0..1. Minecraft'a dokunmaz; 26.4 mixin eklentisi (mixin'lerden önce) ve adaptörü okur.
 * Kurallar 1.21.7-1.21.8'deki render/RenderScale ile aynıdır. Dosya yoksa ya da bozuksa %100 (özellik kapalı).
 */
public record RenderProps(int percent, boolean cas, float sharpness) {
    public static final int MIN_SCALE = 5, MAX_SCALE = 100;
    public static final RenderProps OFF = new RenderProps(MAX_SCALE, true, 0.6f);

    public static RenderProps load(Path gameDir) {
        Path f = gameDir.resolve("hybridengine").resolve("render.properties");
        if (!Files.isRegularFile(f)) return OFF;
        Properties p = new Properties();
        try (Reader r = Files.newBufferedReader(f)) {
            p.load(r);
        } catch (Exception e) {
            return OFF;
        }
        return parse(p);
    }

    static RenderProps parse(Properties p) {
        int s = MAX_SCALE;
        float k = OFF.sharpness;
        try {
            s = Math.max(MIN_SCALE, Math.min(MAX_SCALE, Integer.parseInt(p.getProperty("render.scale", "100").trim())));
        } catch (NumberFormatException e) {
            // geçersiz değer: %100
        }
        try {
            float v = Float.parseFloat(p.getProperty("render.casSharpness", "0.6").trim());
            if (!Float.isNaN(v)) k = Math.max(0f, Math.min(1f, v));
        } catch (NumberFormatException e) {
            // geçersiz değer: varsayılan keskinlik
        }
        return new RenderProps(s, !"false".equalsIgnoreCase(p.getProperty("render.cas", "true").trim()), k);
    }

    /** Ölçekli kenar (en az 1 piksel). */
    public int scaled(int size) {
        return Math.max(1, Math.round(size * (percent / 100f)));
    }
}
