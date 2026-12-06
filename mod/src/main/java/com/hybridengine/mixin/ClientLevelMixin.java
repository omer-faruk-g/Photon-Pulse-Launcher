package com.hybridengine.mixin;

import com.hybridengine.EntityCuller;
import com.hybridengine.LodApplier;
import com.hybridengine.render.RenderScale;
import com.hybridengine.render.SkyOnlyLoad;
import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;

import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.network.chat.Component;
import net.minecraft.world.entity.Entity;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * LOD >= 2 iken istemci tarafı rastgele görüntü tick'lerini (meşale dumanı, yaprak/damla parçacıkları,
 * blokların animateTick'i — her tick oyuncu çevresinde ~1300 rastgele blok) tamamen atlar.
 * Madde 4: görüş dışı / uzak entity'lerin istemci tick'i (lerp, animasyon, item dönmesi) dondurulur.
 * Oyun mantığını etkilemez: yalnızca istemcideki görsel durum. Tahsis yok.
 * benchmark.skyOnly: yerel oyuncu (ve bindiği araç) dışındaki entity tick'leri, block entity tick'leri ve rastgele
 * görüntü tick'leri atlanır. disconnect: SkyOnlyLoad kapanış sırası (yalnızca skyOnly etkinken bir şey yapar).
 */
@Mixin(ClientLevel.class)
public abstract class ClientLevelMixin {
    @Inject(method = "animateTick(III)V", at = @At("HEAD"), cancellable = true)
    private void hybridengine$skipAnimateTick(int x, int y, int z, CallbackInfo ci) {
        if (LodApplier.skipAnimate || RenderScale.skyOnly) ci.cancel();
    }

    @Inject(method = "tickNonPassenger", at = @At("HEAD"), cancellable = true)
    private void hybridengine$freezeUnseen(Entity entity, CallbackInfo ci) {
        if (RenderScale.skyOnly) {
            LocalPlayer p = Minecraft.getInstance().player;
            if (p == null || (entity != p && entity != p.getRootVehicle())) {
                SkyOnlyLoad.entitySkipped++;
                ci.cancel();
            }
            return;
        }
        if (EntityCuller.shouldFreeze(entity)) ci.cancel();
    }

    @WrapWithCondition(method = "tickEntities", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/multiplayer/ClientLevel;tickBlockEntities()V"))
    private boolean hybridengine$skyOnlyBlockEntities(ClientLevel level) {
        if (!RenderScale.skyOnly) return true;
        SkyOnlyLoad.blockEntitySkipped++;
        return false;
    }

    @Inject(method = "disconnect", at = @At("HEAD"))
    private void hybridengine$beforeDisconnect(Component reason, CallbackInfo ci) {
        SkyOnlyLoad.beforeDisconnect();
    }

    @Inject(method = "disconnect", at = @At("TAIL"))
    private void hybridengine$afterDisconnect(Component reason, CallbackInfo ci) {
        SkyOnlyLoad.afterDisconnect();
    }
}
