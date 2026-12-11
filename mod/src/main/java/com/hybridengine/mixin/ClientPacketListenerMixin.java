package com.hybridengine.mixin;

import com.hybridengine.PlayerFx;

import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.network.protocol.game.ClientboundLevelParticlesPacket;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * Oyuncu parçacık kesici (playerParticles.packets): sunucunun bir oyuncunun hemen yanına gönderdiği parçacık
 * paketi render thread'inde işlenirken parçacıklar üretilmez. Paket ağ katmanında normal alınır; Netty thread'indeki
 * ilk çağrıya dokunulmaz (vanilla onu render thread'ine yeniden planlar). Parçacıkların oyun durumu yoktur.
 */
@Mixin(ClientPacketListener.class)
public abstract class ClientPacketListenerMixin {
    @Inject(method = "handleParticleEvent", at = @At("HEAD"), cancellable = true)
    private void hybridengine$playerParticlePacket(ClientboundLevelParticlesPacket packet, CallbackInfo ci) {
        if (!Minecraft.getInstance().isSameThread()) return;
        if (PlayerFx.dropPacket(packet.getX(), packet.getY(), packet.getZ())) ci.cancel();
    }
}
