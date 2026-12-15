package com.hybridengine.vkt;

import com.hybridengine.core.FacePacker;

import net.caffeinemc.mods.sodium.client.render.chunk.terrain.TerrainRenderPass;
import net.caffeinemc.mods.sodium.client.render.chunk.terrain.DefaultTerrainRenderPasses;
import net.caffeinemc.mods.sodium.client.render.chunk.vertex.format.ChunkVertexEncoder;
import net.caffeinemc.mods.sodium.client.render.texture.SpriteUtil;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.texture.TextureAtlasSprite;
import net.minecraft.core.Direction;

/** Sodium BlockRenderer.bufferQuad'dan gelen dörtgeni yakalamayı dener (derleme iş parçacığı, tahsissiz). */
public final class QuadCapture {
    private QuadCapture() {}

    private static final Direction[] DIRS = {Direction.DOWN, Direction.UP, Direction.NORTH, Direction.SOUTH,
            Direction.WEST, Direction.EAST};
    private static final ThreadLocal<float[]> SHADE = ThreadLocal.withInitial(() -> new float[6]);
    private static volatile Object shadeLevel;

    /** true: yakalandı, Sodium'un köşe tamponuna yazılmamalı. */
    public static boolean capture(ChunkVertexEncoder.Vertex[] v, int materialBits, TerrainRenderPass pass,
                                  TextureAtlasSprite sprite) {
        CaptureContext c = CaptureContext.get();
        if (!c.active || sprite == null) return false;
        if (pass != DefaultTerrainRenderPasses.SOLID && pass != DefaultTerrainRenderPasses.CUTOUT) return false;
        if (SpriteUtil.hasAnimation(sprite)) return false;  // animasyonlu dokular Sodium'da kalır (atlas kopyası yok)
        int id = SpriteTable.id(sprite);
        if (id < 0) return false;
        float[] pos = c.pos, ao = c.ao, uv = c.uv;
        int[] col = c.color, light = c.light;
        for (int i = 0; i < 4; i++) {
            ChunkVertexEncoder.Vertex q = v[i];
            pos[3 * i] = q.x;
            pos[3 * i + 1] = q.y;
            pos[3 * i + 2] = q.z;
            col[i] = q.color;
            ao[i] = q.ao;
            uv[2 * i] = q.u;
            uv[2 * i + 1] = q.v;
            light[i] = q.light;
        }
        return FacePacker.tryAdd(c.section, pos, col, ao, uv, light, sprite.getU0(), sprite.getV0(), sprite.getU1(),
                sprite.getV1(), id, materialBits, shade()) > 0;
    }

    // Yön gölgeleri boyuta bağlı (Nether farklı); dünya değişince yenilenir.
    private static float[] shade() {
        float[] s = SHADE.get();
        var level = Minecraft.getInstance().level;
        if (level != null && (s[1] == 0 || shadeLevel != level)) {
            for (int i = 0; i < 6; i++) s[i] = level.getShade(DIRS[i], true);
            shadeLevel = level;
        }
        return s;
    }
}
