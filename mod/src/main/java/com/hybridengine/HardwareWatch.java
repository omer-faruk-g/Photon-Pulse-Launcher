package com.hybridengine;

import java.lang.management.ManagementFactory;
import java.lang.management.MemoryUsage;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Properties;

import com.hybridengine.core.Governor;
import com.hybridengine.core.PipelineInfo;

import net.minecraft.client.Minecraft;
import net.minecraft.network.chat.Component;

import org.lwjgl.glfw.GLFW;
import org.lwjgl.glfw.GLFWVidMode;
import org.lwjgl.opengl.GL15;
import org.lwjgl.opengl.GL33;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * v7.1 donanım bekçisi (MC tarafı): saniyede bir pil, sıcaklık, yığın, VRAM ve kare istatistiklerini toplayıp
 * {@link Governor}'a verir; çıkan FPS sınırı Minecraft.getFramerateLimit'e (MinecraftFpsCapMixin) uygulanır,
 * kullanıcının ayarı değişmez. Dünya çiziminin GPU süresi GL zaman sorgusuyla (4'lü halka, beklemesiz) ölçülür.
 * Ayarlar hybridengine.properties: perf.adaptiveCap (7.1.2, varsayılan kapalı), perf.batteryGuard, perf.thermalGuard, perf.vrr, perf.lowRam,
 * perf.fpsTarget.
 */
public final class HardwareWatch {
    private HardwareWatch() {}

    private static final Logger LOG = LoggerFactory.getLogger("HybridEngine/Watch");
    private static final Governor GOV = new Governor();
    private static final float[] STATS = new float[NativeBridge.STAT_COUNT];
    private static int ticks;
    private static volatile int cap;
    private static boolean on, timer;
    private static final int[] queries = new int[4];
    private static int qHead, qInFlight;
    private static double gpuMs = Double.NaN;
    private static final boolean ANDROID = Boolean.getBoolean("ppl.android") || System.getProperty("java.vendor", "").contains("Android")
            || System.getProperty("os.version", "").startsWith("Android") || System.getenv("POJAV_RENDERER") != null;

    public static void init(Path cfg) {
        Properties p = new Properties();
        try (var r = Files.newBufferedReader(cfg)) {
            p.load(r);
        } catch (Exception ignored) {
        }
        // 7.1.2: Android'de (PPL Android ya da Pojav/Zalith) bekçiler varsayılan kapalı: ısı ve pili Android kendisi
        // yönetir, mobil kare süreleri doğası gereği dalgalıdır ve uyarlanır sınır 300 FPS'i 60'a kilitliyordu.
        // Dosyada açıkça "true" yazılırsa yine açılır.
        boolean desktop = !ANDROID;
        // 7.1.2: uyarlanır sınır her yerde isteğe bağlı (yeni anahtar; eski perf.adaptive=true dosyalarda kalmış olabilir).
        GOV.adaptive = bool(p, "perf.adaptiveCap", false);
        GOV.batteryGuard = bool(p, "perf.batteryGuard", desktop);
        GOV.thermalGuard = bool(p, "perf.thermalGuard", desktop);
        GOV.vrr = bool(p, "perf.vrr", false);
        GOV.lowRamGuard = bool(p, "perf.lowRam", true);
        try {
            GOV.userTarget = Math.max(0, Integer.parseInt(p.getProperty("perf.fpsTarget", "0").trim()));
        } catch (NumberFormatException e) {
            GOV.userTarget = 0;
        }
        on = true;
        LOG.info("Donanim bekcisi: uyarlanir {} pil {} isi {} VRR {} dusuk RAM {} hedef {}", GOV.adaptive, GOV.batteryGuard,
                GOV.thermalGuard, GOV.vrr, GOV.lowRamGuard, GOV.userTarget);
    }

    private static boolean bool(Properties p, String k, boolean d) {
        return Boolean.parseBoolean(p.getProperty(k, Boolean.toString(d)).trim());
    }

    /** MinecraftFpsCapMixin: 0 = sınır yok. */
    public static int cap() {
        return cap;
    }

    // ---- dünya GPU süresi (render thread)
    private static final boolean NO_GL = net.fabricmc.loader.api.FabricLoader.getInstance().isModLoaded("vulkanmod");

    public static void worldStart() {
        if (!on || NO_GL) return;
        if (!timer) {
            timer = true;
            GL15.glGenQueries(queries);
        }
        if (qInFlight == queries.length) collect(true);
        if (qInFlight == queries.length) return;  // sonuç henüz yok: bu kare ölçülmez
        GL15.glBeginQuery(GL33.GL_TIME_ELAPSED, queries[(qHead + qInFlight) % queries.length]);
        qInFlight |= 0x100;  // açık sorgu işareti
    }

    public static void worldEnd() {
        if ((qInFlight & 0x100) == 0) return;
        GL15.glEndQuery(GL33.GL_TIME_ELAPSED);
        qInFlight = (qInFlight & 0xFF) + 1;
        collect(false);
    }

    private static void collect(boolean any) {
        while ((qInFlight & 0xFF) > 0) {
            int q = queries[qHead];
            if (GL15.glGetQueryObjecti(q, GL15.GL_QUERY_RESULT_AVAILABLE) == 0) return;
            long ns = GL33.glGetQueryObjecti64(q, GL15.GL_QUERY_RESULT);
            gpuMs = Double.isNaN(gpuMs) ? ns / 1e6 : gpuMs * 0.9 + ns / 1e6 * 0.1;
            qHead = (qHead + 1) % queries.length;
            qInFlight--;
        }
    }

    // ---- saniyelik örnek (client tick)
    public static void tick(Minecraft mc) {
        if (!on || ++ticks < 20) return;
        ticks = 0;
        double avg = 0, low1 = 0, frameMs = 0;
        if (HybridEngineClient.frameStats(STATS)) {
            avg = STATS[NativeBridge.STAT_FPS];
            float l = STATS[NativeBridge.STAT_LOW1];
            low1 = l > 0 ? 1000.0 / l : 0;
            frameMs = avg > 0 ? 1000.0 / avg : 0;
        }
        int bat = -1;
        boolean onBattery = false;
        int ps = -1;
        try {
            ps = NativeBridge.powerStatus();
        } catch (Throwable ignored) {
        }
        if (ps >= 0) {
            bat = ps & 0xFF;
            onBattery = (ps >> 8) == 0;
        } else {
            int[] lb = linuxBattery();
            if (lb != null) {
                bat = lb[0];
                onBattery = lb[1] != 0;
            }
        }
        MemoryUsage heap = ManagementFactory.getMemoryMXBean().getHeapMemoryUsage();
        double heapPct = heap.getMax() > 0 ? 100.0 * heap.getUsed() / heap.getMax() : 0;
        int hz = com.hybridengine.core.DisplayHz.override();  // Android: glfwstub her zaman 60 der
        long mon = GLFW.glfwGetWindowMonitor(mc.getWindow().getWindow());
        if (mon == 0) mon = GLFW.glfwGetPrimaryMonitor();
        if (hz == 0 && mon != 0) {
            GLFWVidMode vm = GLFW.glfwGetVideoMode(mon);
            if (vm != null) hz = vm.refreshRate();
        }
        boolean act = GOV.step(new Governor.Sample(System.nanoTime() / 1_000_000_000L, avg, low1, frameMs, gpuMs, bat,
                onBattery, linuxTemp(), heapPct, hz, PipelineInfo.vramUsage >> 20, PipelineInfo.vramBudget >> 20,
                mc.options.enableVsync().get()));
        if (GOV.cap != cap) {
            LOG.info("FPS siniri: {} ({})", GOV.cap == 0 ? "yok" : GOV.cap, GOV.capReason);
            cap = GOV.cap;
        }
        PipelineInfo.bottleneck = GOV.bottleneck;
        PipelineInfo.health = GOV.health;
        if (act) lowRam(mc, heapPct);
    }

    // Düşük RAM: görüş mesafesi bu oturum için 2 düşer (en az 6); kullanıcı ayarı LodApplier gibi çıkışta geri döner.
    private static void lowRam(Minecraft mc, double heapPct) {
        int rd = mc.options.renderDistance().get();
        if (rd <= 6) return;
        HybridEngineClient.sessionRenderDistance(mc, rd - 2);
        String msg = String.format(java.util.Locale.ROOT, "Bellek %%%.0f dolu: gorus mesafesi %d -> %d (bu oturum)", heapPct, rd, rd - 2);
        LOG.warn(msg);
        if (mc.player != null) mc.player.displayClientMessage(Component.literal(msg), true);
    }

    // Linux: /sys/class/power_supply/BAT*/capacity + status. Dönüş {yüzde, pilde?1:0} ya da null.
    private static int[] linuxBattery() {
        Path root = Path.of("/sys/class/power_supply");
        if (!Files.isDirectory(root)) return null;
        try (DirectoryStream<Path> ds = Files.newDirectoryStream(root, "BAT*")) {
            for (Path b : ds) {
                int pct = Integer.parseInt(Files.readString(b.resolve("capacity")).trim());
                String st = Files.readString(b.resolve("status")).trim();
                return new int[] {pct, st.equals("Discharging") ? 1 : 0};
            }
        } catch (Exception ignored) {
        }
        return null;
    }

    // Linux: en sıcak thermal_zone (°C). Windows/macOS: okunamaz (NaN) -> ısı bekçisi pasif.
    private static double linuxTemp() {
        Path root = Path.of("/sys/class/thermal");
        if (!Files.isDirectory(root)) return Double.NaN;
        double max = Double.NaN;
        try (DirectoryStream<Path> ds = Files.newDirectoryStream(root, "thermal_zone*")) {
            for (Path z : ds) {
                try {
                    double c = Integer.parseInt(Files.readString(z.resolve("temp")).trim()) / 1000.0;
                    if (c > 0 && c < 150 && (Double.isNaN(max) || c > max)) max = c;
                } catch (Exception ignored) {
                }
            }
        } catch (Exception ignored) {
        }
        return max;
    }
}
