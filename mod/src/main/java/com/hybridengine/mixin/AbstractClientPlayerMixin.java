package com.hybridengine.mixin;

import com.hybridengine.SkinOverride;
import com.llamalad7.mixinextras.injector.ModifyReturnValue;

import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.client.resources.PlayerSkin;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/** HybridLauncher skin'i: yerel oyuncunun getSkin sonucu değiştirilir (zincirlenebilir, @Overwrite yok). */
@Mixin(AbstractClientPlayer.class)
public abstract class AbstractClientPlayerMixin {
    @ModifyReturnValue(method = "getSkin", at = @At("RETURN"))
    private PlayerSkin hybridengine$localSkin(PlayerSkin original) {
        return SkinOverride.apply((AbstractClientPlayer) (Object) this, original);
    }
}
