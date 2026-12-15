package com.hybridengine.vkt;

import com.hybridengine.core.FacePacker;

/**
 * Derleme iş parçacığı başına yakalama durumu. ChunkBuilderMeshingTask.execute başında {@link #begin}, sonunda
 * {@link #finish}; aradaki her Sodium dörtgeni {@link #offer} ile denenir. Tahsissiz (yalnızca finish sonuç kopyalar).
 */
public final class CaptureContext {
    private static final ThreadLocal<CaptureContext> TL = ThreadLocal.withInitial(CaptureContext::new);

    final FacePacker.Section section = new FacePacker.Section();
    final float[] pos = new float[12], ao = new float[4], uv = new float[8];
    final int[] color = new int[4], light = new int[4];
    boolean active;
    int ox, oy, oz, epoch;

    public static CaptureContext get() {
        return TL.get();
    }

    public static void begin(int originX, int originY, int originZ) {
        CaptureContext c = TL.get();
        c.active = VktTerrain.capturing()
                && !VktTerrain.excluded(net.minecraft.core.SectionPos.asLong(originX >> 4, originY >> 4, originZ >> 4));
        c.section.reset();
        c.ox = originX;
        c.oy = originY;
        c.oz = originZ;
        c.epoch = SpriteTable.epoch();
    }

    /** Sonuç (yakalama kapalıysa null). Bağlam sıfırlanır. */
    public static CapturedFaces finish() {
        CaptureContext c = TL.get();
        if (!c.active) return null;
        c.active = false;
        FacePacker.Section s = c.section;
        VktTerrain.countRejects(s.rejects, s.faces());
        if (c.epoch != SpriteTable.epoch()) return null;  // kaynak paketi bu derleme sırasında yeniden yüklendi
        if (s.faces() == 0) return CapturedFaces.EMPTY;
        return new CapturedFaces(c.ox, c.oy, c.oz, java.util.Arrays.copyOf(s.palette, s.paletteSize), s.paletteSize,
                java.util.Arrays.copyOf(s.compact, s.nCompact), s.nCompact, java.util.Arrays.copyOf(s.wide, 2 * s.nWide),
                s.nWide);
    }
}
