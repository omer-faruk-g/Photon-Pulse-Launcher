package com.hybridengine.mixin;

import com.hybridengine.PlayerFx;

import net.minecraft.world.entity.LivingEntity;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * Oyuncu parçacık kesici: sunucunun gönderdiği entity olayları (kırılan eşya, ölüm dumanı vb.) işlenirken üretilen
 * parçacıklar olayın oyuncusuna atfedilir. Olayın kendisi (durum, ses, animasyon) aynen işlenir.
 */
@Mixin(LivingEntity.class)
public abstract class LivingEntityMixin {
    @Inject(method = "handleEntityEvent", at = @At("HEAD"))
    private void hybridengine$fxEnter(byte id, CallbackInfo ci) {
        PlayerFx.enter((LivingEntity) (Object) this);
    }

    @Inject(method = "handleEntityEvent", at = @At("RETURN"))
    private void hybridengine$fxExit(byte id, CallbackInfo ci) {
        PlayerFx.exit((LivingEntity) (Object) this);
    }
}
