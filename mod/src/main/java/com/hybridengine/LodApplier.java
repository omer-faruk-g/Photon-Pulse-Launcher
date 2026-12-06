package com.hybridengine;

import net.minecraft.client.CloudStatus;
import net.minecraft.client.Minecraft;
import net.minecraft.client.Options;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.client.gui.screens.options.OptionsScreen;
import net.minecraft.client.gui.screens.options.OptionsSubScreen;
import net.minecraft.server.level.ParticleStatus;

/**
 * Lua'nın seçtiği LOD'u oyun ayarlarına uygular (yalnızca render thread'i).
 * Kademeler (controller.lua ile aynı):
 *   0 taban | 1 parçacık azalt, varlık x0.85, gölge kapalı | 2 parçacık min, varlık x0.7, bulut kapalı,
 *   animateTick atlanır | 3 varlık x0.5 | 4 render mesafesi -2 | 5 render mesafesi -4 (alt sınır 6)
 * Kurallar:
 *  - Kullanıcının ayarı TABANDIR; LOD yalnızca aşağı çeker, asla tabanın üstüne çıkmaz.
 *  - Ayar ekranı açıkken (vanilla ya da Sodium) ve dünya yokken (ana menü) taban geri yüklenir: kullanıcı kendi
 *    değerlerini görür, options.txt'ye düşürülmüş değer yazılmaz. Ana menüde dünya render edilmez; tick() yakalar.
 *  - Ayar başka bir yoldan değişirse (başka mod, tuş) yeni değer taban kabul edilir.
 *  - Kare başına tahsis yok: ayar yalnızca LOD değişince yazılır (OptionInstance.set tahsis eder, seyrek).
 */
public final class LodApplier {
    public static final int MAX_LOD = 5;
    private static final ParticleStatus[] PARTICLES = {ParticleStatus.ALL, ParticleStatus.DECREASED,
            ParticleStatus.MINIMAL, ParticleStatus.MINIMAL, ParticleStatus.MINIMAL, ParticleStatus.MINIMAL};
    private static final double[] ENTITY_SCALE = {1.0, 0.85, 0.7, 0.5, 0.5, 0.5};
    private static final int[] RD_CUT = {0, 0, 0, 0, 2, 4};
    private static final double ENTITY_MIN = 0.5;  // vanilla kaydırıcının alt sınırı
    private static final int RD_MIN = 6;           // render mesafesi bunun altına çekilmez

    /** LOD >= 2 iken ClientLevel.animateTick atlanır (mixin okur; yalnızca render thread'i). */
    public static boolean skipAnimate;

    private boolean haveBase;
    private ParticleStatus baseParticles, setParticles;  // set*: en son bizim yazdığımız (dış değişiklik tespiti)
    private double baseEntity, setEntity;
    private boolean baseShadows, setShadows;
    private CloudStatus baseClouds, setClouds;
    private int baseRd, setRd;
    private int applied;                  // şu an uygulanmış LOD
    private boolean suspended;            // taban geri yüklü, LOD uygulanmıyor (ayar ekranı / dünya yok)

    /** Taban değişti mi? (ilk kare ya da ayar ekranından dönüş) — çağıran hedef kare süresini yeniden göndermeli. */
    boolean baseChanged;

    int applied() {
        return applied;
    }

    int baseRenderDistance() {
        return baseRd;
    }

    /** Her istemci tick'inde (20 Hz, menüler dahil). Dünyadan çıkınca tabanı geri yükler. */
    void tick(Minecraft mc) {
        if (mc.level == null && !suspended) suspend(mc.options);
    }

    /** Her dünya karesinde çağrılır. */
    void frame(Minecraft mc, int lod) {
        Options o = mc.options;
        if (isOptionsScreen(mc.screen)) {
            if (!suspended) suspend(o);
            return;
        }
        if (!haveBase || suspended || externallyChanged(o)) {
            captureBase(o);
            suspended = false;
        }
        if (lod < 0) lod = 0;
        if (lod > MAX_LOD) lod = MAX_LOD;
        if (lod != applied) apply(o, lod);
    }

    /** Tabanı geri yükler (ayar ekranı, kapanış, kontrolcü hatası). */
    void restore(Options o) {
        if (haveBase && applied != 0) write(o, baseParticles, baseEntity, baseShadows, baseClouds, baseRd);
        applied = 0;
        skipAnimate = false;
        setParticles = baseParticles;
        setEntity = baseEntity;
        setShadows = baseShadows;
        setClouds = baseClouds;
        setRd = baseRd;
    }

    // Vanilla ayar ekranları + Sodium'un kendi ekranı (derleme bağımlılığı olmadan, paket adından).
    // getName() önbellekli String döndürür: tahsis yok.
    private static boolean isOptionsScreen(Screen s) {
        return s instanceof OptionsScreen || s instanceof OptionsSubScreen
                || (s != null && s.getClass().getName().startsWith("net.caffeinemc."));
    }

    private boolean externallyChanged(Options o) {
        return o.particles().get() != setParticles || o.entityDistanceScaling().get() != setEntity
                || o.entityShadows().get() != setShadows || o.cloudStatus().get() != setClouds
                || o.renderDistance().get() != setRd;
    }

    private void suspend(Options o) {
        restore(o);
        suspended = true;
    }

    private void captureBase(Options o) {
        baseParticles = o.particles().get();
        baseEntity = o.entityDistanceScaling().get();
        baseShadows = o.entityShadows().get();
        baseClouds = o.cloudStatus().get();
        baseRd = o.renderDistance().get();
        setParticles = baseParticles;
        setEntity = baseEntity;
        setShadows = baseShadows;
        setClouds = baseClouds;
        setRd = baseRd;
        applied = 0;  // mevcut değerler kullanıcınınki: LOD 0 durumundayız
        skipAnimate = false;
        haveBase = true;
        baseChanged = true;
    }

    private void apply(Options o, int lod) {
        ParticleStatus p = PARTICLES[lod];
        if (p.ordinal() < baseParticles.ordinal()) p = baseParticles;  // kullanıcıdan daha iyi kalite verme
        // Kaydırıcı 0.25 adımlı: yuvarla, tabanı ve alt sınırı aşma.
        double e = Math.round(baseEntity * ENTITY_SCALE[lod] * 4.0) / 4.0;
        e = Math.min(baseEntity, Math.max(ENTITY_MIN, e));
        boolean shadows = baseShadows && lod < 1;
        CloudStatus clouds = lod >= 2 ? CloudStatus.OFF : baseClouds;
        int rd = Math.min(baseRd, Math.max(RD_MIN, baseRd - RD_CUT[lod]));
        write(o, p, e, shadows, clouds, rd);
        // Doğrulanmış değerleri sakla (set aralığa kırpabilir).
        setParticles = o.particles().get();
        setEntity = o.entityDistanceScaling().get();
        setShadows = o.entityShadows().get();
        setClouds = o.cloudStatus().get();
        setRd = o.renderDistance().get();
        skipAnimate = lod >= 2;
        applied = lod;
    }

    // Yalnızca farklı olanı yazar: render mesafesi her set'te tüm chunk'ları yeniden derletir.
    private static void write(Options o, ParticleStatus p, double e, boolean shadows, CloudStatus clouds, int rd) {
        if (o.particles().get() != p) o.particles().set(p);
        if (o.entityDistanceScaling().get() != e) o.entityDistanceScaling().set(e);
        if (o.entityShadows().get() != shadows) o.entityShadows().set(shadows);
        if (o.cloudStatus().get() != clouds) o.cloudStatus().set(clouds);
        if (o.renderDistance().get() != rd) o.renderDistance().set(rd);
    }
}
