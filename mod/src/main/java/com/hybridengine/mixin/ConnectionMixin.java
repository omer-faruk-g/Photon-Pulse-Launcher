package com.hybridengine.mixin;

import com.hybridengine.PacketStats;

import io.netty.channel.ChannelHandlerContext;

import net.minecraft.network.Connection;
import net.minecraft.network.protocol.Packet;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Madde 12 (hazırlık): gelen paketler netty thread'inde türe göre sayılır; hiçbir paket değiştirilmez/atılmaz. */
@Mixin(Connection.class)
public abstract class ConnectionMixin {
    @Inject(method = "channelRead0(Lio/netty/channel/ChannelHandlerContext;Lnet/minecraft/network/protocol/Packet;)V",
            at = @At("HEAD"))
    private void hybridengine$count(ChannelHandlerContext ctx, Packet<?> packet, CallbackInfo ci) {
        PacketStats.count(packet);
    }
}
