package com.hybridengine.mixin.hud;

import com.hybridengine.hud.PingProbe;

import net.minecraft.client.multiplayer.PingDebugMonitor;
import net.minecraft.network.protocol.ping.ClientboundPongResponsePacket;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * v3.3 Ping göstergesi: oyun içi ping/pong yanıtı (1.20.2+ ServerboundPingRequestPacket -> ClientboundPongResponsePacket).
 * ClientPacketListener her pong'u PingDebugMonitor'a verir; paket, isteğin gönderildiği Util.getMillis() değerini taşır.
 * Yalnızca hud.ping=true iken uygulanır.
 */
@Mixin(PingDebugMonitor.class)
public abstract class PingPongMixin {
    @Inject(method = "onPongReceived", at = @At("HEAD"))
    private void hybridengine$pong(ClientboundPongResponsePacket packet, CallbackInfo ci) {
        PingProbe.onPong(packet.time());
    }
}
