package com.hybridengine.core;

import java.util.Locale;

/**
 * v7.1 donanım bekçisi + uyarlanır FPS hedefi + darboğaz analizi (saf mantık, saniyede bir {@link #step}).
 * MC tarafı (HardwareWatch) ölçümleri toplar, buradan çıkan sınırı Minecraft.getFramerateLimit'e uygular.
 *
 * <ul>
 *   <li>Pil: prizden çekilmişse (pil bekçisi açık) 30 FPS.</li>
 *   <li>Isı: CPU/GPU sıcaklığı okunabiliyorsa (Linux) 90 °C üstünde 30 FPS, 80 °C altına inince kalkar.</li>
 *   <li>VRR: tazeleme hızı - 3 (G-Sync/FreeSync penceresinde kalır, isteğe bağlı).</li>
 *   <li>Uyarlanır hedef: %1 düşük ortalamanın yarısının altında 3 sn kalırsa sınır, %1 düşüğün ~1.4 katına iner (en az
 *   60, 7.1.2'den beri en az ekran tazeleme hızı: sınır ekranın gösterebildiğinin altına hiç inmez); 10 sn kararlı
 *   kalırsa %15 gevşer, ortalamaya yetişince kalkar. Amaç takılmayı azaltmak, ortalamayı değil.</li>
 *   <li>Düşük RAM: yığın %88 üstünde 3 sn kalırsa bir kez "görüş mesafesini düşür" eylemi (60 sn aralıkla).</li>
 * </ul>
 */
public final class Governor {
    public boolean adaptive = true, batteryGuard = true, thermalGuard = true, vrr = false, lowRamGuard = true;
    public int userTarget;  // 0: yok

    public int cap;          // uygulanacak FPS sınırı, 0 = yok
    public String capReason = "";
    public String bottleneck = "", health = "";
    private int adaptiveCap, unstable, stable, highHeap;
    private boolean hot;
    private long lastRamActionSec = Long.MIN_VALUE / 2;

    /** Bir saniyelik ölçüm. Bilinmeyen değerler: NaN ya da -1. */
    public record Sample(long sec, double avgFps, double low1Fps, double frameMs, double gpuMs, int batteryPct,
                         boolean onBattery, double tempC, double heapPct, int refreshHz, long vramUsedMb,
                         long vramBudgetMb, boolean vsync) {}

    /** Dönüş true: düşük RAM eylemi şimdi yapılmalı. */
    public boolean step(Sample s) {
        // Isı (histerezis)
        if (!Double.isNaN(s.tempC())) {
            if (s.tempC() >= 90) hot = true;
            else if (s.tempC() < 80) hot = false;
        } else {
            hot = false;
        }
        // Uyarlanır hedef
        if (adaptive && s.avgFps() > 0 && s.low1Fps() > 0) {
            boolean spiky = s.low1Fps() < 0.5 * s.avgFps() && s.avgFps() > 75;
            if (spiky) {
                stable = 0;
                if (++unstable >= 3) {
                    int floor = Math.max(60, s.refreshHz());  // 7.1.2: 120 Hz telefonu 60'a kilitlemesin
                    int c = (int) Math.max(floor, Math.round(s.low1Fps() * 1.4 / 5) * 5);
                    if (adaptiveCap == 0 || c < adaptiveCap) adaptiveCap = c;
                    unstable = 0;
                }
            } else {
                unstable = 0;
                if (adaptiveCap > 0 && ++stable >= 10) {
                    adaptiveCap = (int) Math.round(adaptiveCap * 1.15);
                    stable = 0;
                    if (adaptiveCap >= s.avgFps() * 1.5 || adaptiveCap > 1000) adaptiveCap = 0;
                }
            }
        } else if (!adaptive) {
            adaptiveCap = 0;
        }
        // Sınırların en küçüğü
        int c = 0;
        String why = "";
        if (userTarget > 0) { c = userTarget; why = "hedef"; }
        if (adaptiveCap > 0 && (c == 0 || adaptiveCap < c)) { c = adaptiveCap; why = "uyarlanir (takilma)"; }
        if (vrr && !s.vsync() && s.refreshHz() > 30) {
            int v = s.refreshHz() - 3;
            if (c == 0 || v < c) { c = v; why = "VRR " + s.refreshHz() + " Hz"; }
        }
        if (batteryGuard && s.onBattery() && (c == 0 || 30 < c)) { c = 30; why = "pil"; }
        if (thermalGuard && hot && (c == 0 || 30 < c)) { c = 30; why = "isi"; }
        cap = c;
        capReason = why;

        // Darboğaz
        if (s.avgFps() <= 0) bottleneck = "olculuyor";
        else if (c > 0 && s.avgFps() >= c * 0.93) bottleneck = "FPS siniri (" + why + ")";
        else if (s.vsync() && s.refreshHz() > 0 && s.avgFps() >= s.refreshHz() * 0.93) bottleneck = "VSync";
        else if (!Double.isNaN(s.gpuMs()) && s.gpuMs() > 0 && s.frameMs() > 0)
            bottleneck = s.gpuMs() >= 0.85 * s.frameMs()
                    ? String.format(Locale.ROOT, "GPU (dunya %.1f / kare %.1f ms)", s.gpuMs(), s.frameMs())
                    : String.format(Locale.ROOT, "CPU (dunya GPU %.1f / kare %.1f ms)", s.gpuMs(), s.frameMs());
        else bottleneck = "CPU/GPU ayrimi yok (zaman sorgusu kapali)";
        if (s.low1Fps() > 0 && s.low1Fps() < 0.4 * s.avgFps()) bottleneck += ", takilma: %1 dusuk " + Math.round(s.low1Fps());

        // Sağlık paneli
        StringBuilder h = new StringBuilder(96);
        if (s.batteryPct() >= 0) h.append("Pil %").append(s.batteryPct()).append(s.onBattery() ? " (pilde)" : " (prizde)");
        else h.append("Pil yok/bilinmiyor");
        if (!Double.isNaN(s.tempC())) h.append(String.format(Locale.ROOT, " | %.0f C", s.tempC())).append(hot ? " SICAK" : "");
        h.append(String.format(Locale.ROOT, " | RAM %%%.0f", s.heapPct()));
        if (s.vramBudgetMb() > 0) h.append(" | VRAM ").append(s.vramUsedMb()).append('/').append(s.vramBudgetMb()).append(" MB");
        health = h.toString();

        // Düşük RAM
        if (lowRamGuard && s.heapPct() >= 88) {
            if (++highHeap >= 3 && s.sec() - lastRamActionSec >= 60) {
                highHeap = 0;
                lastRamActionSec = s.sec();
                return true;
            }
        } else {
            highHeap = 0;
        }
        return false;
    }
}
