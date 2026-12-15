package com.hybridengine.core;

import java.time.LocalDateTime;
import java.time.format.DateTimeFormatter;
import java.util.List;

/**
 * v4.0 benchmark kartı: kart tuşuna (varsayılan F9) basınca son 60 saniyenin özetini
 * hybridengine/bench/<yyyyMMdd-HHmmss>.json olarak yazar. Kartı (PNG) Photon Pulse Launcher hemen çizer ve
 * ekran görüntüleri klasörüne kaydeder (launcher/src/benchcard.cpp); mod tarafında çizim yapılmaz.
 */
final class BenchExport {
    private BenchExport() {}

    static String write(Host h, CoreConfig cfg, FrameClock clock, ModSampler sampler) {
        FrameClock.Stats s = clock.stats(60);
        if (s == null || s.frames() < 30) return "Benchmark icin yeterli kare yok (birkac saniye oyna)";
        LocalDateTime now = LocalDateTime.now();
        StringBuilder sb = new StringBuilder(640);
        sb.append("{\"version\":1,\"time\":").append(Json.q(now.format(DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm"))));
        sb.append(",\"mc\":").append(Json.q(Adapters.minecraft())).append(",\"loader\":\"fabric\"");
        String backend = FeatureGate.ready() ? FeatureGate.backendName() : h.renderer();
        boolean vm = FeatureGate.backend() == GraphicsBackendDetector.Backend.VULKAN_MOD;
        sb.append(",\"renderer\":").append(Json.q(backend)).append(",\"gpu\":").append(Json.q(vm ? "" : h.gpu()));
        sb.append(",\"backend\":").append(Json.q(backend)).append(",\"backendDetail\":").append(Json.q(FeatureGate.detail()));
        sb.append(",\"cpu\":\"\",\"category\":").append(Json.q(cfg.category)).append(",\"player\":").append(Json.q(h.player()));
        sb.append(",\"avgFps\":").append(Json.num(s.avgFps())).append(",\"peakFps\":").append(Json.num(s.peakFps()));
        sb.append(",\"low1Fps\":").append(Json.num(s.low1Fps())).append(",\"frameMs\":").append(Json.num(s.frameMs()));
        sb.append(",\"seconds\":").append(Json.num(s.seconds())).append(",\"frames\":").append(s.frames());
        PipelineInfo.appendJson(sb);  // v7.1: hat etiketi, elenen %, darboğaz, sağlık
        long n = sampler == null ? 0 : sampler.samples();
        sb.append(",\"samples\":").append(n).append(",\"mods\":[");
        if (sampler != null && n > 0) {
            List<ModSampler.Cost> l = sampler.snapshot();
            for (int i = 0; i < Math.min(5, l.size()); i++) {
                double share = l.get(i).samples() / (double) n;
                if (i > 0) sb.append(',');
                sb.append("{\"id\":").append(Json.q(l.get(i).id())).append(",\"name\":").append(Json.q(l.get(i).name()))
                        .append(",\"share\":").append(Json.num(share)).append(",\"ms\":").append(Json.num(share * s.frameMs())).append('}');
            }
        }
        sb.append("]}\n");
        String file = now.format(DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss")) + ".json";
        boolean ok = Json.write(cfg.dir.resolve("bench").resolve(file), sb.toString());
        return ok ? String.format(java.util.Locale.ROOT, "Benchmark kaydedildi: %.0f FPS ortalama, %.0f %%1 dusuk (kart: Photon Pulse Launcher)",
                s.avgFps(), s.low1Fps()) : "Benchmark dosyasi yazilamadi";
    }
}
