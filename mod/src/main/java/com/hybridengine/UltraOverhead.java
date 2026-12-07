package com.hybridengine;

import java.lang.reflect.Field;
import java.lang.reflect.Method;

import com.hybridengine.render.RenderScale;

/**
 * Ultra Benchmark'ta görünür çıktısı olmayan ek yükler (SelfTest A/B anahtarları):
 * <ul>
 * <li>Sodium Extra FPS sayacı: katmanı kapalıyken istatistik hesabı (FrameCounterMixin).</li>
 * <li>Entity outline birleştirmesi: benchmark.skyOnly'de varlık çizilmez, outline hedefi boştur (LevelRendererMixin).</li>
 * </ul>
 * Normal oyunda (skyOnly kapalı) hiçbiri etkili değildir.
 */
public final class UltraOverhead {
    private UltraOverhead() {}

    public static boolean skipCounter = true, skipOutline = true;
    public static long countersSkipped, outlinesSkipped;

    private static Method options;
    private static Field extra, showFps;
    private static boolean failed;

    public static boolean skipSodiumExtraCounter() {
        if (!skipCounter || failed || !PresentCap.ultra() || sodiumExtraOverlay()) return false;
        countersSkipped++;
        return true;
    }

    public static boolean skipOutline() {
        if (!skipOutline || !RenderScale.skyOnly) return false;
        outlinesSkipped++;
        return true;
    }

    // Sodium Extra "FPS göster" açık mı? Okunamazsa açık say (sayaç çalışsın).
    private static boolean sodiumExtraOverlay() {
        try {
            if (options == null) {
                Class<?> mod = Class.forName("me.flashyreese.mods.sodiumextra.client.SodiumExtraClientMod");
                options = mod.getMethod("options");
                extra = options.getReturnType().getField("extraSettings");
                showFps = extra.getType().getField("showFps");
            }
            return showFps.getBoolean(extra.get(options.invoke(null)));
        } catch (Throwable t) {
            failed = true;
            HybridEngineClient.LOG.info("Sodium Extra ayari okunamadi, FPS sayaci atlanmaz: {}", t.toString());
            return true;
        }
    }
}
