package com.hybridengine.core;

/**
 * v4.0 özellikleri tek giriş noktası: kısa komutlar, Mod FPS Analizi ve benchmark kartı tuşu. Adaptör açılışta
 * init(), her istemci tick'inde tick(), her karede frame() çağırır. Kapalı özelliğin sınıfı yüklenmez, karede iş
 * yapılmaz: hepsi kapalıysa tick() ve frame() yalnızca birkaç null denetimidir.
 */
public final class Features {
    private static Host host;
    private static CoreConfig cfg;
    private static FrameClock clock;
    private static QuickCommands quick;
    private static ModSampler sampler;
    private static CpsMeter cps;
    private static boolean benchWasDown;
    private static boolean gateStarted;

    private Features() {}

    /** Render thread'inden (onInitializeClient). ownCps: adaptör CPS sayacını çekirdekten alır. */
    public static void init(Host h, boolean ownCps) {
        host = h;
        cfg = CoreConfig.get();
        if (!cfg.quick.isEmpty()) quick = new QuickCommands(cfg.quick);
        if (cfg.analysis || cfg.benchKey != Integer.MIN_VALUE) clock = new FrameClock();
        if (cfg.analysis) sampler = ModSampler.start(Thread.currentThread(), cfg, clock);
        if (ownCps && cfg.hudCps) cps = new CpsMeter();
        ClientBoot.LOG.info("HybridEngine v4 ozellikleri | kisa komut {} | mod analizi {} | kart tusu {}", cfg.quick.size(),
                cfg.analysis ? "acik (" + cfg.analysisIntervalMs + " ms)" : "kapali", cfg.benchKey != Integer.MIN_VALUE ? "acik" : "kapali");
    }

    public static void tick() {
        if (host == null) return;
        if (!gateStarted) gateStarted = FeatureGate.tryResolve(host);  // v5.0: grafik motoru bir kez algılanır
        if (quick != null) quick.tick(host);
        if (clock != null && cfg.benchKey != Integer.MIN_VALUE) {
            boolean down = !host.screenOpen() && host.down(cfg.benchKey);
            if (down && !benchWasDown) host.notify(BenchExport.write(host, cfg, clock, sampler));
            benchWasDown = down;
        }
    }

    public static void frame() {
        if (clock != null) clock.frame();
        if (cps != null) cps.frame(host);
    }

    public static CpsMeter cps() {
        return cps;
    }

    public static CoreConfig config() {
        return cfg != null ? cfg : CoreConfig.get();
    }
}
