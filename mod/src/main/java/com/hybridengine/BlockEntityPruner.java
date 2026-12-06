package com.hybridengine;

import net.minecraft.core.BlockPos;
import net.minecraft.world.level.block.entity.BannerBlockEntity;
import net.minecraft.world.level.block.entity.BedBlockEntity;
import net.minecraft.world.level.block.entity.BellBlockEntity;
import net.minecraft.world.level.block.entity.BlockEntity;
import net.minecraft.world.level.block.entity.BrushableBlockEntity;
import net.minecraft.world.level.block.entity.CampfireBlockEntity;
import net.minecraft.world.level.block.entity.ChestBlockEntity;
import net.minecraft.world.level.block.entity.DecoratedPotBlockEntity;
import net.minecraft.world.level.block.entity.EnchantingTableBlockEntity;
import net.minecraft.world.level.block.entity.EnderChestBlockEntity;
import net.minecraft.world.level.block.entity.LecternBlockEntity;
import net.minecraft.world.level.block.entity.ShulkerBoxBlockEntity;
import net.minecraft.world.level.block.entity.SignBlockEntity;
import net.minecraft.world.level.block.entity.SkullBlockEntity;

/**
 * Madde 5: sandık, tabela, bayrak, kafa vb. tekil BE çizimlerini mesafe sınırı + frustum testiyle atlar.
 * Yalnızca boyutu bilinen (≤ 1 blok taşan) türler: işaret feneri, end geçidi, yapı bloğu gibi büyük çizimlere dokunulmaz.
 * Fener, eşya çerçevesi, harita BE değildir (chunk mesh / entity).
 */
public final class BlockEntityPruner {
    private BlockEntityPruner() {}

    private static final int NONE = 0, SIGN = 1, OTHER = 2;
    /** [baskı][tür] mesafe sınırı (blok); 0 = sınır yok (vanilla). */
    private static final int[][] CAP = {{0, 32, 0}, {0, 16, 32}, {0, 16, 24}, {0, 12, 16}};
    private static final double PAD = 1.0;  // kutu payı: sandık kapağı, ayaklı bayrak, tabela yazısı

    private static int kind(BlockEntity be) {
        if (be instanceof SignBlockEntity) return SIGN;  // asılı tabela da
        if (be instanceof ChestBlockEntity || be instanceof EnderChestBlockEntity || be instanceof ShulkerBoxBlockEntity
                || be instanceof BannerBlockEntity || be instanceof SkullBlockEntity || be instanceof BedBlockEntity
                || be instanceof DecoratedPotBlockEntity || be instanceof LecternBlockEntity
                || be instanceof CampfireBlockEntity || be instanceof BrushableBlockEntity
                || be instanceof EnchantingTableBlockEntity || be instanceof BellBlockEntity)
            return OTHER;  // sandık alt sınıfı: tuzaklı sandık
        return NONE;
    }

    /** true = bu karede çizme. Tahsis yok. */
    public static boolean skip(BlockEntity be) {
        if (!HybridFlags.blockEntityCull || !HybridFlags.planesValid) return false;
        int k = kind(be);
        if (k == NONE) return false;
        BlockPos p = be.getBlockPos();
        float x0 = (float) (p.getX() - PAD - HybridFlags.camX), x1 = x0 + 1 + 2 * (float) PAD;
        float y0 = (float) (p.getY() - PAD - HybridFlags.camY), y1 = y0 + 1 + 2 * (float) PAD;
        float z0 = (float) (p.getZ() - PAD - HybridFlags.camZ), z1 = z0 + 1 + 2 * (float) PAD;

        int pr = HybridFlags.pressure;
        int cap = CAP[pr < 0 ? 0 : Math.min(pr, 3)][k];
        if (cap > 0) {
            float cx = x0 + 0.5f + (float) PAD, cy = y0 + 0.5f + (float) PAD, cz = z0 + 0.5f + (float) PAD;
            if (cx * cx + cy * cy + cz * cz > (float) cap * cap) {
                HybridFlags.beSkipped++;
                return true;
            }
        }
        float[] pl = HybridFlags.planes;
        for (int i = 0; i < 24; i += 4) {  // p-köşe testi (native cull ile aynı kural)
            float nx = pl[i], ny = pl[i + 1], nz = pl[i + 2];
            float d = nx * (nx >= 0 ? x1 : x0) + ny * (ny >= 0 ? y1 : y0) + nz * (nz >= 0 ? z1 : z0) + pl[i + 3];
            if (d < 0) {
                HybridFlags.beSkipped++;
                return true;
            }
        }
        return false;
    }
}
