package com.hybridengine;

import com.hybridengine.core.ClumpCounter;

import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.ExperienceOrb;
import net.minecraft.world.entity.item.ItemEntity;

/**
 * 7.5 yığın sınırı: aynı blok hücresindeki yer eşyalarından en çok {@link #ITEMS}, XP kürelerinden {@link #ORBS} tanesi
 * bu karede çizilir (EntityRenderer.shouldRender sonucu). Tahsis yok; render thread'i. Bkz. {@link ClumpCounter}.
 */
public final class ItemClump {
    private ItemClump() {}

    public static final int ITEMS = 4, ORBS = 2;
    private static final ClumpCounter counter = new ClumpCounter(4096);

    /** true: görünür olsa da çizilmesin. */
    public static boolean skip(Entity e) {
        if (!HybridFlags.itemClump) return false;
        int kind;
        int limit;
        if (e instanceof ItemEntity) {
            kind = 1;
            limit = ITEMS;
        } else if (e instanceof ExperienceOrb) {
            kind = 2;
            limit = ORBS;
        } else return false;
        counter.newFrame(HybridFlags.frame);
        if (counter.over(ClumpCounter.cell(e.getBlockX(), e.getBlockY(), e.getBlockZ(), kind), limit)) {
            HybridFlags.clumpSkipped++;
            return true;
        }
        return false;
    }
}
