package com.hybridengine.mixin;

import io.netty.channel.Channel;

import net.minecraft.network.Connection;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

/** SkyOnlyLoad kapanış sırası: istemci ve yerleşik sunucu tarafı netty kanalları. */
@Mixin(Connection.class)
public interface ConnectionAccessor {
    @Accessor("channel")
    Channel hybridengine$channel();
}
