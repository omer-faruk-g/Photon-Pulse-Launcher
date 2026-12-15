package com.hybridengine.core;

import java.util.Locale;

/**
 * v7.1 grafik hattı durumu: F3/HUD satırı, F9 benchmark JSON'u ve teşhis için tek yer. MC tarafındaki hibrit Vulkan
 * arazi hattı (VktTerrain) ve donanım bekçileri (HardwareWatch) yazar; okurlar tahsissiz hazır metin alır.
 */
public final class PipelineInfo {
    private PipelineInfo() {}

    public static final String LABEL_HYBRID = "Hibrit Vulkan (arazi)";
    public static final String LABEL_NATIVE_VK = "Native Vulkan";
    public static final String LABEL_GL = "OpenGL (Sodium)";

    /** Etkin hat etiketi (F9 kartı ve HUD). */
    public static volatile String label = LABEL_GL;
    /** Hibrit hat neden kapalı / açık (kısa Türkçe metin). */
    public static volatile String reason = "";
    /** Son istatistikler (yarım saniyede bir güncellenir). */
    public static volatile int sections, visible, frustumCulled, hizCulled;
    public static volatile long facesCompact, facesWide;
    public static volatile double terrainGpuMs, poolUsedPct;
    public static volatile long vramBudget, vramUsage;
    /** Darboğaz analizi ve donanım sağlığı (HardwareWatch). */
    public static volatile String bottleneck = "", health = "";
    private static volatile String hudLine = "";

    public static double culledPct() {
        int total = visible + frustumCulled + hizCulled;
        return total == 0 ? 0 : 100.0 * (frustumCulled + hizCulled) / total;
    }

    public static double hizPct() {
        int total = visible + frustumCulled + hizCulled;
        return total == 0 ? 0 : 100.0 * hizCulled / total;
    }

    /** İstatistik güncellemesinden sonra çağrılır (hazır metin; karede tahsis yok). */
    public static void rebuildHud() {
        StringBuilder sb = new StringBuilder(160).append("Hat: ").append(label);
        if (label.equals(LABEL_HYBRID)) {
            sb.append(String.format(Locale.ROOT, " | bolum %d, elenen %%%.0f (Hi-Z %%%.0f) | yuz %dk | GPU %.2f ms | havuz %%%.0f",
                    sections, culledPct(), hizPct(), (facesCompact + facesWide) / 1000, terrainGpuMs, poolUsedPct));
            if (vramBudget > 0)
                sb.append(String.format(Locale.ROOT, " | VRAM %d/%d MB", vramUsage >> 20, vramBudget >> 20));
        } else if (!reason.isEmpty()) {
            sb.append(" (").append(reason).append(')');
        }
        hudLine = sb.toString();
    }

    public static String hudLine() {
        return hudLine;
    }

    /** F9 JSON alanları (BenchExport). */
    static void appendJson(StringBuilder sb) {
        sb.append(",\"pipeline\":").append(Json.q(label)).append(",\"pipelineReason\":").append(Json.q(reason));
        sb.append(",\"culledPct\":").append(Json.num(culledPct())).append(",\"hizPct\":").append(Json.num(hizPct()));
        sb.append(",\"terrainGpuMs\":").append(Json.num(terrainGpuMs)).append(",\"sections\":").append(sections);
        sb.append(",\"vramBudgetMb\":").append(vramBudget >> 20).append(",\"vramUsageMb\":").append(vramUsage >> 20);
        sb.append(",\"bottleneck\":").append(Json.q(bottleneck)).append(",\"health\":").append(Json.q(health));
    }
}
