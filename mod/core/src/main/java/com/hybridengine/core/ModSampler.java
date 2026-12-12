package com.hybridengine.core;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.LocalDateTime;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.stream.Stream;

import net.fabricmc.loader.api.FabricLoader;
import net.fabricmc.loader.api.ModContainer;

/**
 * v4.0 Mod FPS Analizi: render thread'in yığın izi ayrı bir daemon thread'den düzenli aralıklarla (varsayılan 10 ms)
 * okunur. Her örnek, en içteki mod koduna (sınıfın paketi ya da Fabric Mixin'in "handler$..$modid$.." adlı enjekte
 * metodu) yazılır. Bir modun payı x ortalama kare süresi = tahmini ms/kare. Spark benzeri örnekleme: kesin değil ama
 * hangi modun FPS yediğini güvenilir biçimde sıralar. Yalnızca "[ ] Mod FPS Analizi" tikliyken bu sınıf yüklenir.
 */
public final class ModSampler implements Runnable {
    public record Cost(String id, String name, long samples) {}

    private static final String MC = "minecraft";
    private final Thread target;
    private final int intervalMs;
    private final FrameClock clock;
    private final Path out;
    private final Map<String, String> pkgToMod = new HashMap<>();
    private final Map<String, String> classToMod = new HashMap<>();
    private final Map<String, String> idByMixinName = new HashMap<>();
    private final Map<String, String> names = new HashMap<>();
    private final Map<String, long[]> counts = new HashMap<>();
    private volatile long samples;
    private volatile List<Cost> snapshot = List.of();

    private ModSampler(Thread target, int intervalMs, FrameClock clock, Path out) {
        this.target = target;
        this.intervalMs = intervalMs;
        this.clock = clock;
        this.out = out;
    }

    static ModSampler start(Thread renderThread, CoreConfig cfg, FrameClock clock) {
        ModSampler s = new ModSampler(renderThread, cfg.analysisIntervalMs, clock, cfg.dir.resolve("analysis").resolve("last.json"));
        Thread t = new Thread(s, "HybridEngine-ModSampler");
        t.setDaemon(true);
        t.start();
        Runtime.getRuntime().addShutdownHook(new Thread(s::write, "HybridEngine-ModSampler-save"));
        return s;
    }

    @Override
    public void run() {
        index();
        long nextWrite = System.nanoTime() + 10_000_000_000L;
        while (target.isAlive()) {
            try {
                Thread.sleep(intervalMs);
            } catch (InterruptedException e) {
                return;
            }
            StackTraceElement[] st = target.getStackTrace();
            if (st.length == 0) continue;
            String mod = attribute(st);
            counts.computeIfAbsent(mod, k -> new long[1])[0]++;
            samples++;
            if (System.nanoTime() >= nextWrite) {
                snapshot = top();
                write();
                nextWrite = System.nanoTime() + 10_000_000_000L;
            }
        }
    }

    /** Mod paketleri: her modun kök klasöründe .class içeren paketler (bir kez, örnekleme thread'inde). */
    private void index() {
        for (ModContainer c : FabricLoader.getInstance().getAllMods()) {
            String id = c.getMetadata().getId();
            if (id.equals(MC) || id.equals("java") || id.equals("fabricloader")) continue;
            String owner = c.getContainingMod().map(p -> p.getMetadata().getId()).orElse(id);  // fabric-api modülleri
            names.putIfAbsent(owner, FabricLoader.getInstance().getModContainer(owner).map(p -> p.getMetadata().getName()).orElse(owner));
            idByMixinName.put(id, owner);
            idByMixinName.put(id.replace('-', '_'), owner);
            for (Path root : c.getRootPaths()) {
                try (Stream<Path> w = Files.walk(root, 6)) {
                    w.filter(p -> p.toString().endsWith(".class")).forEach(p -> {
                        Path rel = root.relativize(p).getParent();
                        if (rel == null) return;
                        String pkg = rel.toString().replace('/', '.').replace('\\', '.');
                        pkgToMod.putIfAbsent(pkg, owner);
                    });
                } catch (IOException | RuntimeException ignored) {
                    // okunamayan kök: o modun sınıfları "minecraft" sayılır
                }
            }
        }
    }

    private String attribute(StackTraceElement[] st) {
        for (StackTraceElement e : st) {
            String m = e.getMethodName();
            if (m.indexOf('$') > 0) {  // Fabric Mixin: handler$zza000$sodium$onRender
                String[] parts = m.split("\\$");
                if (parts.length >= 4) {
                    String owner = idByMixinName.get(parts[2]);
                    if (owner != null) return owner;
                }
            }
            String cls = e.getClassName();
            String mod = classToMod.get(cls);
            if (mod == null) {
                int dot = cls.lastIndexOf('.');
                mod = dot < 0 ? "" : pkgToMod.getOrDefault(cls.substring(0, dot), "");
                if (classToMod.size() < 200_000) classToMod.put(cls, mod);
            }
            if (!mod.isEmpty()) return mod;
        }
        return MC;
    }

    private List<Cost> top() {
        List<Cost> l = new ArrayList<>();
        for (Map.Entry<String, long[]> e : new HashMap<>(counts).entrySet())
            if (!e.getKey().equals(MC)) l.add(new Cost(e.getKey(), names.getOrDefault(e.getKey(), e.getKey()), e.getValue()[0]));
        l.sort((a, b) -> Long.compare(b.samples(), a.samples()));
        return l.size() > 15 ? new ArrayList<>(l.subList(0, 15)) : l;
    }

    /** Son sonuç: en çok örnek alan modlar (benchmark kartı için). */
    public List<Cost> snapshot() {
        return snapshot;
    }

    public long samples() {
        return samples;
    }

    synchronized void write() {
        long n = samples;
        if (n == 0) return;
        List<Cost> l = top();
        snapshot = l;
        FrameClock.Stats s = clock.stats(600);
        double frameMs = s == null ? 0 : s.frameMs();
        StringBuilder sb = new StringBuilder(512);
        sb.append("{\"version\":1,\"time\":").append(Json.q(LocalDateTime.now().format(DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm"))));
        sb.append(",\"mc\":").append(Json.q(Adapters.minecraft()));
        sb.append(",\"category\":").append(Json.q(CoreConfig.get().category));
        sb.append(",\"backend\":").append(Json.q(FeatureGate.backendName())).append(",\"backendDetail\":").append(Json.q(FeatureGate.detail()));
        sb.append(",\"samples\":").append(n).append(",\"intervalMs\":").append(intervalMs);
        sb.append(",\"frameMs\":").append(Json.num(frameMs));
        if (s != null) sb.append(",\"avgFps\":").append(Json.num(s.avgFps()));
        // v5.1: saniye başına kare süresi serisi (launcher'daki yumuşak eğrili grafik için), [ortalama, en kötü] ms
        float[][] series = clock.series();
        sb.append(",\"frametimes\":[");
        for (int i = 0; i < series.length; i++) {
            if (i > 0) sb.append(',');
            sb.append('[').append(Json.num2(series[i][0])).append(',').append(Json.num2(series[i][1])).append(']');
        }
        sb.append(']');
        sb.append(",\"mods\":[");
        for (int i = 0; i < l.size(); i++) {
            Cost c = l.get(i);
            double share = c.samples() / (double) n;
            if (i > 0) sb.append(',');
            sb.append("{\"id\":").append(Json.q(c.id())).append(",\"name\":").append(Json.q(c.name()))
                    .append(",\"share\":").append(Json.num(share)).append(",\"ms\":").append(Json.num(share * frameMs)).append('}');
        }
        sb.append("]}\n");
        Json.write(out, sb.toString());
    }
}
