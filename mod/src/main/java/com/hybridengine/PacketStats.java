package com.hybridengine;

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;

import net.minecraft.network.protocol.BundlePacket;
import net.minecraft.network.protocol.Packet;
import net.minecraft.network.protocol.PacketFlow;
import net.minecraft.network.protocol.game.ClientboundAddEntityPacket;
import net.minecraft.network.protocol.game.ClientboundBlockUpdatePacket;
import net.minecraft.network.protocol.game.ClientboundEntityPositionSyncPacket;
import net.minecraft.network.protocol.game.ClientboundLevelChunkWithLightPacket;
import net.minecraft.network.protocol.game.ClientboundLightUpdatePacket;
import net.minecraft.network.protocol.game.ClientboundMoveEntityPacket;
import net.minecraft.network.protocol.game.ClientboundRemoveEntitiesPacket;
import net.minecraft.network.protocol.game.ClientboundRotateHeadPacket;
import net.minecraft.network.protocol.game.ClientboundSectionBlocksUpdatePacket;
import net.minecraft.network.protocol.game.ClientboundSetEntityDataPacket;
import net.minecraft.network.protocol.game.ClientboundSetEntityMotionPacket;
import net.minecraft.network.protocol.game.ClientboundSetEquipmentPacket;
import net.minecraft.network.protocol.game.ClientboundTeleportEntityPacket;
import net.minecraft.network.protocol.game.ClientboundUpdateAttributesPacket;

/**
 * Madde 12 (hazırlık): istemciye gelen paketleri netty thread'inde türe göre sayar. Paket DÜŞÜRÜLMEZ:
 * istemcide entity/chunk paketi atmak dünya durumunu bozar; gerçek filtreleme sunucu tarafında yapılmalı.
 * Bu sayaçlar hangi paket türünün ana thread'i yorduğunu ölçmek için. Tek yazar (bağlantının netty thread'i),
 * okuyucu render thread'i: opaque okuma/yazma yeter, tahsis yok.
 */
public final class PacketStats {
    private PacketStats() {}

    public static final int CHUNK = 0, LIGHT = 1, MOVE = 2, DATA = 3, SPAWN = 4, BLOCK = 5, BUNDLE = 6, OTHER = 7, COUNT = 8;
    public static final String[] NAMES = {"chunk", "isik", "hareket", "veri", "ekle/sil", "blok", "paket-grubu", "diger"};
    private static final long[] counts = new long[COUNT];
    private static final long[] last = new long[COUNT];
    private static final VarHandle LONGS = MethodHandles.arrayElementVarHandle(long[].class);

    public static void count(Packet<?> p) {
        if (!HybridFlags.packetStats || p.type().flow() != PacketFlow.CLIENTBOUND) return;  // tümleşik sunucu tarafı hariç
        int k = kind(p);
        LONGS.setOpaque(counts, k, (long) LONGS.getOpaque(counts, k) + 1);
    }

    private static int kind(Packet<?> p) {
        if (p instanceof ClientboundLevelChunkWithLightPacket) return CHUNK;
        if (p instanceof ClientboundLightUpdatePacket) return LIGHT;
        if (p instanceof ClientboundMoveEntityPacket || p instanceof ClientboundEntityPositionSyncPacket
                || p instanceof ClientboundTeleportEntityPacket || p instanceof ClientboundRotateHeadPacket
                || p instanceof ClientboundSetEntityMotionPacket) return MOVE;
        if (p instanceof ClientboundSetEntityDataPacket || p instanceof ClientboundUpdateAttributesPacket
                || p instanceof ClientboundSetEquipmentPacket) return DATA;
        if (p instanceof ClientboundAddEntityPacket || p instanceof ClientboundRemoveEntitiesPacket) return SPAWN;
        if (p instanceof ClientboundBlockUpdatePacket || p instanceof ClientboundSectionBlocksUpdatePacket) return BLOCK;
        if (p instanceof BundlePacket) return BUNDLE;
        return OTHER;
    }

    /** Son çağrıdan beri gelen paket sayıları {@code out}'a (COUNT eleman); toplamı döner. Render thread'i. */
    public static long delta(long[] out) {
        long sum = 0;
        for (int i = 0; i < COUNT; i++) {
            long c = (long) LONGS.getOpaque(counts, i);
            out[i] = c - last[i];
            last[i] = c;
            sum += out[i];
        }
        return sum;
    }
}
